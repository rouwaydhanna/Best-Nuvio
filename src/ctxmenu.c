#include "undo.h"
#include "queue.h"
#include "ctxmenu.h"
#include "card_open.h"
#include "schedule.h"
#include "episodes.h"
#include "catalog.h"
#include "discovery.h"
#include "sync_progress.h"
#include "watched.h"
#include "trakt.h"
#include "trakt_ratings.h"
#include "simkl.h"
#include "extras.h"
#include "gfx.h"
#include "text.h"
#include "tex_cache.h"
#include "layout.h"
#include "anim.h"
#include "settings.h"
#include "progress.h"
#include "dropped.h"
#include "watch_service.h"
#include "watched_ep.h"
#include "saved.h"
#include "recommend.h"
#include "rec_send.h"
#include "buttons.h"
#include "badges.h"
#include "lang.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "pointer.h"
#include "home.h"

// Keeps Trakt's public header stable: these reads are the internal contract
// between the modal and the port's own asynchronous writes.
extern int trakt_op_state(int kind);
extern int trakt_watchlist_kind(const char *imdb, const char *kind, int add);
extern int trakt_watched_kind(const char *imdb, const char *kind, int mark);
extern int cat_history_state_item(int idx_);
extern int cat_history_state_id(const char *imdb, const char *kind);
extern void cat_history_set_id(const char *imdb, const char *kind, int watched);

enum { CTX_OP_NONE, CTX_OP_LIST = 1, CTX_OP_HISTORY = 2 };
enum { CTX_PENDING = 1, CTX_CONFIRMED = 2, CTX_CRASH = 3 };

// MEASURED in the 1.0.4 bundle: the dialog is 37.5vw wide (720 px at 1920).
#define CTX_W      720.0f
#define CTX_PAD     44.0f
#define CTX_LINE   BUTTON_H_PRIMARY // same height as the detail's primary button
#define CTX_GAP     BUTTON_GAP         // the same rhythm between the app's actions
#define CTX_CAB    158.0f     // title, states and the group's label
#define CTX_FOOTER   0.0f   // the key hints that used to sit here are gone (1.8.0)

// SAVED IS A FACT ABOUT THE TITLE, NOT THE CARD. Holding OK on a card in
// "Trending" of a title that is in Saved offered "Save", because that
// CatItem copy does not have the mark — only the watchlist's does. It asks all the
// sources that know: the card's copy, the local list, any other copy of the
// catalog (Trakt watchlist) and Simkl's Plan to Watch.
static int titleSaved(const CatItem *ci) {
  if (!ci) return 0;
  if (ci->inList) return 1;
  if (!ci->imdb[0]) return 0;
  return saved_has(ci->imdb) || cat_imdb_in_list(ci->imdb) ||
         (simkl_active() && simkl_in_plantowatch(ci->imdb));
}

static int   is_open, idx = -1, focus, pedDetails = -1;
static float anim;
static int   op, intent, stateOp;
static int   mirrorApplied;
// THE WRITE IN PROGRESS BELONGS TO SIMKL, and not to Trakt (issue #110): it tells
// ctx_update which state to query. The numbers of the two states are the
// same (SMK_OP_* = CTX_*), so the rest of the state machinery does not change.
static int   opSimkl;
// Phrase in place of "Biblioteca atualizada" when the target is Simkl and there is no
// link: this TV's list was written, Simkl's was not — and the screen says so.
static const char *noticeOp;
static char  opImdb[16];
static volatile int holdActive, holdCancelled, holdReady;
// THE OK THAT OPENED THE MODAL IS STILL PRESSED DOWN.
//
// The poster's menu opens AT THE THRESHOLD, with the finger still on the button (home.c
// fires in home_update, not on KEYUP) — and that is on purpose: waiting for the
// release would make the indicator complete on screen with nothing happening. The price is that the
// remote's auto-repeat keeps sending KEYDOWN of OK, and the just-
// opened modal treated them as a choice: "when the modal opens and I'm still
// holding, it clicks by itself".
//
// While this mark holds, OK chooses nothing here. It drops on the first
// KEYUP of OK — that is, it requires a NEW tap, which is what the owner expects.
static volatile int waitingRelease;
static Uint32 holdSince;

// PANEL MODE: the same menu, opened by HOLDING OK on a row of the Saved
// panel (saved_panel.c, owner 25/09/2026: "hold to remove, or more
// info").
//
// WHY A COPY AND NOT THE INDEX. The panel shows titles that are NOT in the
// catalog — the local list is drawn from its own file, before discovery
// answers (see saved_panel.c) — and for those no index exists. The
// copy is the title; the catalog, when it has the same IMDb, is still what
// answers (itemCurrent), because it has progress, seasons and the mark.
//
// THE REST IS THE SAME MENU: same card, same pills, same wait for Trakt's
// 2xx and the same write path of OP_LIST (saved_set + Trakt or
// Simkl + mirror). A panel-specific "Remove" would be the fifth door
// writing the same mark, and the defect of the four "+" of the sibling app (saved.h)
// started exactly like this.
static int     ofPanel;
static CatItem copyPanel;
// Removed through the panel: the menu leaves by itself when the removal CONFIRMS — the row
// no longer exists behind it, and the panel's focus went to the next one.
static int     closeToConfirm;
static char    pedDetailsImdb[24];
static float   hintCx = -1.0f;   // center of the circular indicator; <0 = screen

static int keyOk(SDL_Keycode k) {
  return k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE;
}

// The home is what knows the focused item, so it keeps deciding which
// index to hand to ctx_open on KEYUP. This observer provides the feedback
// during the hold and arms the long window; arrows/Back invalidate the gesture
// before the home can turn it into an action.
static int observeHold(void *u, SDL_Event *e) {
  (void)u;
  if (e->type == SDL_KEYDOWN) {
    SDL_Keycode k = e->key.keysym.sym;
    if (keyOk(k) && !e->key.repeat) {
      holdActive = 1;
      holdCancelled = 0;
      holdReady = 0;
      holdSince = SDL_GetTicks();
    } else if (holdActive &&
               (k == SDLK_UP || k == SDLK_DOWN || k == SDLK_LEFT ||
                k == SDLK_RIGHT || k == SDLK_AC_BACK || k == SDLK_ESCAPE ||
                k == SDLK_BACKSPACE || e->key.keysym.scancode == NV_SCANCODE_BACK)) {
      holdCancelled = 1;
    }
  } else if (e->type == SDL_KEYUP && keyOk(e->key.keysym.sym)) {
    if (holdActive && !holdCancelled && SDL_GetTicks() - holdSince >= NV_HOLD_MS)
      holdReady = 1;
    holdActive = 0;
    waitingRelease = 0;
  }
  return 0;
}

// FOUR: details, save, watched (only on movie/series) and remove from
// Continue watching (only on an item with progress).
//
// IT WAS THREE, AND THE FOURTH EXISTED ANYWAY. On a movie with progress all four
// conditions hold at the same time and build() wrote to ops[3] — outside the
// vector. The symptom that arrived (issue #36) was the mildest possible:
// focusAnim was only animated up to CTX_MAX, so the menu's last row NEVER
// lit up ("doesn't go white to show it is selected"). The draw went up to nOps and
// read focusAnim[3], which nobody wrote.
//
// The Continue watching option came in after the other three, and the cap
// stayed where it was. That is why the append now goes through join(), which checks the
// cap in one place: a fifth option stops appearing, instead of corrupting
// memory.
// FIVE since "Recomendar a um amigo" came in. The cap has to go up ALONG WITH
// the new option: the fourth option existed before CTX_MAX became 4 and the
// symptom was a write outside the vector (issue #36). join() checks the cap in
// one place, so a sixth option stops appearing instead of corrupting
// memory — but "stops appearing" is also a defect, and that is why the number goes up
// here and not silently.
#define CTX_MAX 11
static struct { const char *rot; int action; } ops[CTX_MAX];
static int nOps;
static float focusAnim[CTX_MAX];
static int holdObserver;
enum { OP_DETAILS, OP_LIST, OP_WATCHED, OP_REMOVE_RESUME, OP_RECOMMEND, OP_RATE,
       OP_QUEUE, OP_OF_START, OP_DISMISS, OP_REMIND, OP_DROP, OP_N };
// Each action's line on the card: where it is (in lines), how much of it shows, and
// its last words, for the one an answer has just taken away (see ctx_draw).
static struct { float at, a; const char *rot;
                const char *name; char value[48], was[48]; float mix; int warn; } lineOf[OP_N];
// OPENED FROM THE "RESUME NOW" ROW (Roro, 2026-12-07): two more rows at the top,
// "Start from beginning" and "Dismiss from Resume". Dismiss only drops that row;
// progress stays, so the title keeps its Continue watching card. Armed by the
// home right before ctx_open and consumed by it.
static int daResumed, resumedArmed, pedOfStart = -1;

// RATING on Trakt, one row that cycles on OK: Loved it (10) -> Liked it (7) ->
// Didn't like it (3) -> no rating. A number given on Trakt itself that is none of
// these shows as it is ("8 of 10") and is one more stop of the round, so passing
// through the choices and back leaves it as it was.
static const int RATINGS[] = { 10, 7, 3, 0 };
static char ownId[64];
static int ownRating;
static const char *ratingWords(int rating) {
  static char n[24];
  if (rating < 0) return "Asking Trakt...";
  if (!rating) return "None yet";
  if (rating == 10 || rating == 7 || rating == 3) return rating == 10 ? "Loved it" : rating == 7 ? "Liked it" : "Didn't like it";
  snprintf(n, sizeof n, i18n("%d of 10"), rating);
  return n;
}
static const char *labelRating(int rating) {
  static char n[40];
  if (rating <= 0) return "Rate on Trakt";
  if (rating == 10 || rating == 7 || rating == 3)
    return rating == 10 ? "Rating: Loved it" : rating == 7 ? "Rating: Liked it" : "Rating: Didn't like it";
  snprintf(n, sizeof n, i18n("Rating: %d of 10"), rating);
  return n;
}
static int nextRating(const char *id, int rating) {
  int i;
  for (i = 0; i < 4 && RATINGS[i] != rating; i++) {}
  if (i == 4 && rating > 0) { snprintf(ownId, sizeof ownId, "%s", id); ownRating = rating; }
  if (i == 3 && !strcmp(ownId, id)) return ownRating;
  return RATINGS[i < 3 ? i + 1 : 0];
}

// --- RECOMMEND: THE FLOW NO LONGER LIVES HERE -------------------------------
//
// "Who to" and "what to say" were TWO PAGES INSIDE THIS MODAL until the detail
// screen asked for the same flow through the circular button. Two copies of the same
// lists would diverge at the first change — and the first change was already
// requested: pairing by code and the honest empty state. The screens became
// rec_send.c, and this file does what the detail screen also does: it opens the
// shared modal and gets out of the way.

static int indexCurrent(void) {
  int n = cat_n();
  int found;
  // In panel mode the index is just "does the catalog have this title?" — it may not,
  // and then the copy answers (itemCurrent).
  if (ofPanel) return copyPanel.imdb[0] ? cat_index_by_imdb(copyPanel.imdb) : -1;
  if (n < 1 || idx < 0 || idx >= n) return -1;
  if (opImdb[0]) {
    found = cat_index_by_imdb(opImdb);
    // The response may arrive after discovery swaps the block. Never
    // reuse `idx` in that case, since it may be another title.
    return found;
  }
  return idx;
}

// The menu's title: the catalog's copy when it exists, otherwise (only in panel
// mode) the copy the panel handed over. NULL when there is no title anymore.
static const CatItem *itemCurrent(void) {
  int i = indexCurrent();
  const CatItem *ci = i >= 0 ? cat_item(i) : NULL;
  if (!ci && ofPanel && copyPanel.imdb[0]) ci = &copyPanel;
  return ci;
}

// -1 not queried, 0 not watched, 1 watched. By id, so it holds for the copy too.
// "Watched" is the same answer the Home check gives (cat_item_watched: progress
// or history under the IMDb or TMDB id); otherwise the history's own -1/0.
static int historyOf(const CatItem *ci) {
  if (!ci) return -1;
  if (cat_item_watched(ci)) return 1;
  return cat_history_state_id(ci->imdb, ci->kind) == 0 ? 0 : -1;
}

// A show that was started: one can only give up on those. For the others there is
// "Remove from Saved".
static int started(const CatItem *ci) {
  return !strcmp(ci->kind, "series") && ci->imdb[0] &&
         (ci->progress > 0 || ci->resumeFollowing || watched_ep_count(ci->imdb) > 0 || historyOf(ci) == 1);
}
static int givenUp(const CatItem *ci) { return !strcmp(ci->kind, "series") && dropped_has(ci->imdb); }

// THE ONLY PATH INTO ops[]. See the note on CTX_MAX.
static void join(const char *rot, int action) {
  if (nOps >= CTX_MAX) return;
  ops[nOps].rot = rot; ops[nOps].action = action; nOps++;
}

static void build(void) {
  if (nOps && (!is_open || closeToConfirm)) return;   // on its way out: it keeps its lines
  int i = indexCurrent();
  const CatItem *ci = itemCurrent();
  nOps = 0;
  if (!ci) return;
  // "Mais informações" in the panel, which is the name the owner gave when asking; the
  // effect is the same as the poster's "Ver detalhes" (the title's page).
  if (daResumed) {
    join("Start from beginning", OP_OF_START);
    join("Dismiss from Resume now", OP_DISMISS);
  }
  join(ofPanel ? "More info" : "View details", OP_DETAILS);
  // Without an IMDb there is no supported remote endpoint for this action. Do not offer
  // a button that would only seem to work and would invent local state.
  if (ci->imdb[0]) {
    // THE SAME VERB AS THE PANEL AND THE "+" BUTTON. It used to be "Adicionar à biblioteca",
    // and "Library" is the name of a SCREEN — the person read the label, went to the
    // Library screen and found no relation to the "+" they had pressed in the
    // detail. Now the three doors of the same action (the "+", this row and the BLUE
    // key's panel) use the word "save", and all of them write to the same place.
    join(stateOp == CTX_PENDING && op == CTX_OP_LIST
             ? (intent ? "Saving..." : "Removing from Saved...")
             : (titleSaved(ci) ? "Remove from Saved" : "Save"),
           OP_LIST);
  }
  // The web only offers "watched" on movies and series — not on channels or events,
  // which are types the owner's addons also declare.
  //
  // IN THE PANEL, SERIES ONLY WITH THE CATALOG. The local list's copy does not have the
  // seasons, and unmarking a series on Simkl without them erases the series from its
  // library there (see watched.c/simkl.c). Movies do not have this risk.
  if (ci->imdb[0] && (!strcmp(ci->kind, "movie") || !strcmp(ci->kind, "series")) &&
      (!ofPanel || i >= 0 || !strcmp(ci->kind, "movie"))) {
    join(stateOp == CTX_PENDING && op == CTX_OP_HISTORY
             ? (intent ? "Marking as watched..."
                         : "Marking as unwatched...")
             : (historyOf(ci) == 1 ? "Mark as unwatched"
                                     : "Mark as watched"),
           OP_WATCHED);
  }
  // REMOVE FROM "CONTINUE WATCHING".
  //
  // Only shows on an item that HAS progress, or is the next episode of a show in the
  // row: the only cases where the action means anything, and offering it on every card
  // would clutter the menu with a button that does nothing. A next episode has no
  // progress, and until 2.12.1 nothing here could take one out (Roro, 2026-12-25).
  //
  // Distinct from "mark as watched": that one is history on Trakt and applies to
  // the title; this one erases the local RESUME POSITION, which is what makes the
  // card appear in the row. Whoever finished a movie wants both; whoever gave up
  // midway wants only this one.
  // The panel's menu is the short one the owner asked for (remove, more info,
  // watched): this one and the one below are the home poster's actions.
  if (!ofPanel && (ci->progress > 0 || ci->resumeFollowing) && ci->imdb[0] && !givenUp(ci)) {
    join("Remove from Continue Watching", OP_REMOVE_RESUME);
  }
  // GIVING UP ON A SHOW (Roro, 2027-01-01). The one above lasts until the next episode;
  // this one until the show is played again (dropped.h).
  if (givenUp(ci) || started(ci)) join(givenUp(ci) ? "Bring the show back" : "Drop show", OP_DROP);
  // ONLY EXISTS IF THE PACKAGE HAS THE SERVICE. Without NUVIO_REC_URL compiled in,
  // recommend_active() is 0 and this row never shows — the owner publishes builds
  // like that, and a menu item that only gives an error is worse than no item.
  if (ci->imdb[0] == 't' && (!strcmp(ci->kind, "movie") || !strcmp(ci->kind, "series")))
    join(queue_has(ci->imdb) ? "Remove from queue" : "Add to queue", OP_QUEUE);
  // Only where there is something to be reminded of (schedule.c decides). A movie's is
  // its digital release, and it is on when the movie is saved.
  { int film = !strcmp(ci->kind, "movie");
    if (ci->imdb[0] && (film ? schedule_digital_to_come(ci->imdb, NULL) : schedule_can_remember(ci->imdb)))
      join((film ? titleSaved(ci) : schedule_reminder(ci->imdb)) ? "Turn the reminder off"
           : film ? "Remind me of the digital release" : "Remind me", OP_REMIND); }
  if (trakt_active() && ci->imdb[0] &&
      (!strcmp(ci->kind, "movie") || !strcmp(ci->kind, "series")))
    join(labelRating(trakt_rating(ci->imdb, ci->kind)), OP_RATE);
  if (!ofPanel && recommend_active() && ci->imdb[0] &&
      (!strcmp(ci->kind, "movie") || !strcmp(ci->kind, "series"))) {
    join("Recommend to a friend", OP_RECOMMEND);
  }
  // THE FOCUS HAS TO FIT THE LIST THAT WAS JUST BUILT.
  //
  // build() runs again on every confirmation, and the list SHRINKS in real
  // cases: marking as watched erases the resume position, and with that
  // "Tirar de Continuar assistindo" ceases to exist. If the focus was on it,
  // `foco` now points outside — and then the draw paints no row
  // there (the loop goes up to nOps) and apply() exits early on `foco >= nOps`. On the TV
  // that is exactly "it jumps and does nothing".
  if (focus >= nOps) focus = nOps > 0 ? nOps - 1 : 0;
  if (focus < 0) focus = 0;
}

static void openCommon(int idx_);
void ctx_open(int idx_) {
  if (holdCancelled) {
    holdCancelled = 0;
    holdReady = 0;
    return;
  }
  if (idx_ < 0 || idx_ >= cat_n() || !cat_item(idx_)) { resumedArmed = 0; return; }
  ofPanel = 0;
  daResumed = resumedArmed; resumedArmed = 0;
  openCommon(idx_);
}
void ctx_mark_resumed(void) { resumedArmed = 1; }
int ctx_asked_of_start(void) { int v = pedOfStart; pedOfStart = -1; return v; }

// What the two doors do the same. Kept separate so panel mode is not a
// second copy of the initialization that diverges at the first fix.
static void openCommon(int idx_) {
  // The long press already consumed the gesture on the home. Clearing the sentinel here keeps the
  // next KEYUP from being reused as a selection inside the modal.
  holdReady = 0;
  if (ofPanel) card_open_from((GfxRect){ 0, 0, 0, 0 }, NULL, 0);
  card_open_taken();
  waitingRelease = 1;   // the OK that opened it is still pressed down; see the note above
  idx = idx_; focus = 0; is_open = 1; pedDetails = -1;
  pedDetailsImdb[0] = 0;
  closeToConfirm = 0;
  op = CTX_OP_NONE; intent = 0; stateOp = 0;
  mirrorApplied = 0;
  opImdb[0] = 0;
  memset(focusAnim, 0, sizeof focusAnim);
  nOps = 0;
  build();
}

void ctx_open_saved(const CatItem *title_text) {
  daResumed = resumedArmed = 0;
  if (holdCancelled) {
    holdCancelled = 0;
    holdReady = 0;
    return;
  }
  if (!title_text || !title_text->imdb[0]) return;
  copyPanel = *title_text;
  // THE TITLE'S ID, never the episode's: it is what the local list, the watchlist and
  // the account store (saved.h), and what Trakt receives on the DELETE.
  saved_id_title(title_text->imdb, copyPanel.imdb, sizeof copyPanel.imdb);
  if (!copyPanel.kind[0]) snprintf(copyPanel.kind, sizeof copyPanel.kind, "movie");
  ofPanel = 1;
  openCommon(-1);
}

int ctx_of_panel(void) { return is_open && ofPanel; }
void ctx_center_hint(float cx) { hintCx = cx; }

const char *ctx_asked_details_imdb(void) {
  static char s[24];
  if (!pedDetailsImdb[0]) return NULL;
  snprintf(s, sizeof s, "%s", pedDetailsImdb);
  pedDetailsImdb[0] = 0;
  return s;
}

int ctx_is_open(void) { return is_open; }
int ctx_visible(void) { return is_open || anim >= 0.01f; }
void ctx_close(void) {
  is_open = 0;
  pedDetails = -1;
  pedDetailsImdb[0] = 0;
  holdActive = holdCancelled = holdReady = waitingRelease = 0;
  op = CTX_OP_NONE;
  stateOp = 0;
}
int ctx_asked_details(void) { int v = pedDetails; pedDetails = -1; return v; }

// THE LOCAL MIRROR OF "WATCHED", separate from whoever confirms: with Trakt it
// runs after the 2xx (ctx_update); without Trakt it runs right away (aplicar), because
// there is no response to wait for.
static void mirrorWatched(int current, const CatItem *ci, int intent) {
  cat_item_set_watched(ci, intent);
  // MARKING AS WATCHED ERASES THE RESUME POSITION.
  //
  // cat_history_set_id only writes to a side table of
  // history, and the "Continue watching" row does not read from it: it
  // reads progresso/remainingMin/temporada/episodio from the item itself. Without
  // this the card stayed there with a full bar after the title
  // was marked as seen — the report's "I remove it from watch and the card does
  // not leave".
  //
  // It is the SAME pair that "Tirar de Continuar assistindo" does just
  // below, and for the same reason: whoever finished has nothing to
  // resume. Only in the "watched" direction; unmarking does not invent a
  // position that nobody saved.
  if (intent) {
    char key2[192];
    prog_key(key2, sizeof key2, ci->imdb, ci->season, ci->episode2);
    prog_remove(key2);
    // The same three sources as "Tirar de Continuar assistindo": whoever
    // marked as seen also does not want the resume card back
    // on the next cycle.
    trakt_playback_remove(ci->imdb);
    simkl_playback_remove(ci->imdb);
    sync_progress_remove(key2);
    cat_reset_progress(current);
  } else {
    // UNMARKING DROPS A FINISHED POSITION TOO: a 100% record on this TV is
    // also "watched" (cat_item_watched), and the check would stay.
    prog_mark_removed(ci->imdb);
    cat_reset_progress(current);
    // And a show's episodes, or its page would find them all watched and mark
    // the show again.
    episodes_show_marked(current, 0);
  }
}

static void apply(void) {
  int current = indexCurrent();
  const CatItem *ci = itemCurrent();
  int action;
  if (!ci || focus < 0 || focus >= nOps) return;
  action = ops[focus].action;
  // ONLY WAITING BLOCKS, and not "there has already been an operation".
  //
  // The old guard was `operacao != CTX_OP_NONE && estado != FALHA`, and
  // since `operacao` never goes back to NENHUMA while the modal is open, the
  // FIRST confirmed action locked all the others: after adding to the
  // library, "Desmarcar como assistido" in the same modal simply did
  // nothing. You had to close and reopen, and nobody guesses that.
  //
  // While the request is in flight, waiting still applies: two
  // simultaneous writes to the same surface are what cannot happen.
  if (action != OP_DETAILS && stateOp == CTX_PENDING) return;
  if (action == OP_REMIND && !strcmp(ci->kind, "movie")) action = OP_LIST;
  switch (action) {
    case OP_DETAILS:
      // The panel resolves by IMDb (spanel_asked_open -> app.c), because its
      // title may have no index; the home keeps going by index.
      if (ofPanel) snprintf(pedDetailsImdb, sizeof pedDetailsImdb, "%s", ci->imdb);
      else pedDetails = idx;
      break;
    case OP_LIST:
      // Captures the intent BEFORE any write. The same value goes on to
      // the POST and only reaches the local mirror after a 2xx response.
      intent = !titleSaved(ci);
      snprintf(opImdb, sizeof opImdb, "%s", ci->imdb);
      op = CTX_OP_LIST;
      closeToConfirm = ofPanel && !intent;
      opSimkl = 0;
      noticeOp = NULL;
      mirrorApplied = 0;
      stateOp = CTX_PENDING;
      // LOCAL FIRST AND ALWAYS. It is synchronous and cannot fail over the network, so it
      // happens outside the state machinery below; see saved.h for why it
      // is the only destination that survives closing the app.
      if (intent) { undo_forget(ci->imdb); if (givenUp(ci)) dropped_back(ci->imdb); }   // as on Trakt
      saved_set(ci, intent);
      // UNSAVING WAITS FOR NO ONE: it is done here and now, and the request to
      // Trakt or Simkl leaves when the Undo pill goes away (undo.c).
      // TRAKT CHOSEN AND NOT LINKED falls into the local branch, as Simkl without
      // a link already did. Before it was CTX_CRASH with the local list ALREADY written: the
      // title left the file, the catalog's mark stayed, and the Saved panel's
      // "Remover" (the default of "Where + saves" is Trakt) left the
      // row on screen with "Nao foi possivel". The detail's "+" (app.c) always
      // marked the local one in this case; now both doors agree.
      if (intent && settings_saved_no_trakt() && trakt_active()) {
        if (!trakt_watchlist_kind(ci->imdb, ci->kind, intent))
          stateOp = CTX_CRASH;
      } else if (intent && settings_saved_no_simkl() && simkl_active()) {
        opSimkl = 1;
        if (!simkl_list_kind(ci->imdb, ci->kind, intent))
          stateOp = CTX_CRASH;
      } else {
        // Simkl chosen and not linked: the local list was already written, and the
        // modal says why Simkl did not receive it.
        if (intent) noticeOp = simkl_notice_no_link(settings_saved_no_simkl());
        // SIMKL'S PLAN TO WATCH. The "-" only goes to Simkl when the title is
        // in the known Plan to Watch: /sync/history/remove erases the history
        // of the whole title (see simkl.h). Outside it the "-" is local only.
        else undo_offer_unsave(ci->imdb, ci->kind,
               (settings_saved_no_trakt() && trakt_active() ? UNDO_TRAKT : 0) |
               (settings_saved_no_simkl() && simkl_active() &&
                simkl_in_plantowatch(ci->imdb) ? UNDO_SIMKL : 0));
        // WITHOUT TRAKT THERE IS NOTHING TO WAIT FOR, and leaving CTX_PENDING here would be a
        // modal stuck forever: ctx_update only leaves the wait by querying
        // trakt_op_state, and no operation was opened there. The local write
        // has already finished, so the correct state is "confirmed" — and it is what
        // makes the mirror (cat_set_in_list) run on the next frame.
        stateOp = CTX_CONFIRMED;
        mirrorApplied = 1;
        cat_set_in_list(current, intent);
        cat_set_in_list_imdb(opImdb, intent);
        desc_rebuild_rows();
        // Unsaved: the menu leaves, the pill below says it and offers it back.
        if (!intent) { is_open = 0; closeToConfirm = 0; }
      }
      build();
      break;
    case OP_WATCHED:
      // Progress and resume position, not history. Only a confirmed history
      // snapshot can flip the action to "unmark".
      intent = historyOf(ci) == 1 ? 0 : 1;
      snprintf(opImdb, sizeof opImdb, "%s", ci->imdb);
      op = CTX_OP_HISTORY;
      opSimkl = 0;
      noticeOp = NULL;
      mirrorApplied = 0;
      stateOp = CTX_PENDING;
      // SIMKL AND NUVIO ACCOUNT, on a thread (watched.c), with or without Trakt. Before this there
      // was only Trakt, and without it this action was "[trakt] historico recusado:
      // Trakt desligado" and CTX_CRASH — the owner's "without trakt the watched
      // is not working". The seasons go along because unmarking a series on Simkl without
      // them would erase the series from its library there (see simkl.c).
      watched_title(ci->imdb, ci->kind, ci->seasons, ci->nSeasons, intent,
                   watched_dests());
      if (trakt_active()) {
        // The Trakt path DID NOT CHANGE: same request, same wait, mirror only
        // after the 2xx in ctx_update.
        if (!trakt_watched_kind(ci->imdb, ci->kind, intent))
          stateOp = CTX_CRASH;
      } else {
        // WITHOUT TRAKT THERE IS NO RESPONSE TO WAIT FOR (the same reasoning as the "+" on the
        // Nuvio List, above): the local state is this TV's truth, applied now,
        // and the account gives it back on the next pull (sync.c applies the account's
        // watched items precisely when Trakt is off).
        mirrorWatched(current, ci, intent);
        stateOp = CTX_CONFIRMED;
        mirrorApplied = 1;
        desc_rebuild_rows();
      }
      build();
      break;
    case OP_OF_START:
      pedOfStart = idx;
      is_open = 0;
      break;
    case OP_DISMISS:
      home_dismiss_ret();
      is_open = 0;
      break;
    case OP_QUEUE:
      queue_toggle(ci->imdb, ci->kind, ci->title_text);
      build();
      break;
    case OP_REMIND:
      schedule_toggle_reminder(ci->imdb);
      build();
      break;
    case OP_RATE:
      trakt_rate(ci->imdb, ci->kind, nextRating(ci->imdb, trakt_rating(ci->imdb, ci->kind)));
      build();
      break;
    case OP_RECOMMEND:
      // CLOSES THIS MODAL AND OPENS THE SHARED ONE. The poster's menu spoke of a
      // home INDEX; from there on what rules is a copy of the CatItem, for the
      // same reason saved_panel.c copies: the catalog vector swaps its block
      // on every republish by discovery.
      if (rec_send_open(ci)) is_open = 0;
      break;
    case OP_DROP: {
      char id[sizeof ci->imdb];   // `ci` moves, as below
      snprintf(id, sizeof id, "%s", ci->imdb);
      if (givenUp(ci)) {
        dropped_back(id);
        snprintf(opImdb, sizeof opImdb, "%s", id);   // its card may come back and move the others
        build();
        // "Continue Watching" is back on the list too: the same line keeps the focus.
        for (int k = 0; k < nOps; k++) if (ops[k].action == OP_DROP) focus = k;
      } else {
        cw_service_drop(id);
        undo_offer_drop(id);
        is_open = 0;
      }
      break;
    }
    case OP_REMOVE_RESUME: {
      // COPY FIRST: `ci` points into the catalog's block, and
      // desc_remove_resume shifts that block (the next item takes its
      // place). After it, `ci->imdb` is already ANOTHER title.
      char imdb[sizeof ci->imdb], key2[192];
      int temp = ci->season, ep = ci->episode2;
      snprintf(imdb, sizeof imdb, "%s", ci->imdb);
      prog_key(key2, sizeof key2, imdb, temp, ep);
      // Local and immediate effect, BEFORE the network: zeroes what the caption draws
      // at this index (the card may be in a catalog row with a bar) and
      // desc_remove_resume erases the record, stamps the removal and removes the card
      // from "Continue watching" by identity, raising the revision — the home
      // reassembles in this same frame. Before, the revision did not rise and the home (short
      // guard from 1.4) kept the old count: the card was covered by its
      // neighbor and the last one showed up repeated until the next republish
      // (measured in tests/cwremover.sh; see removeDaWindow in catalog.c).
      cat_reset_progress(current);
      desc_remove_resume(imdb, temp, ep);
      // THE THREE SOURCES, and not just the local one — issue #22.
      //
      // The resume row is the merge of the local record, Trakt's /sync/playback
      // (and Simkl's, #110) and the Nuvio account's progress. Erasing only the
      // local one made the entry come back on the next cycle, from any
      // of the others: "I select remove, the prompt goes away and nothing is removed".
      //
      // The remote DELETEs leave when the Undo pill goes away (undo.c), on
      // their own thread. With the desc_remove_resume stamp the order does not
      // matter: a rebuild that reads Trakt before the DELETE arrives gets
      // the old paused_at, and the removal wins (prog_removed_wins).
      undo_offer_resume(imdb, key2);
      is_open = 0;
      break;
    }
  }
  if (action == OP_DETAILS) is_open = 0;
}

void ctx_event(const SDL_Event *e) {
  int k;
  if (!is_open) return;
  // THE RELEASE COMES THROUGH HERE TOO, and not only through observeHold's
  // SDL_AddEventWatch: with the modal open, app.c hands the event to this function and
  // there is no guarantee the watch saw the same KEYUP (keys injected
  // from /tmp/nuvio-key, for example, do not go through SDL's queue).
  // Without this line the mark would never drop by this path and the modal would stay
  // deaf to OK.
  if (e->type == SDL_KEYUP && keyOk(e->key.keysym.sym)) waitingRelease = 0;
  if (e->type != SDL_KEYDOWN) return;
  k = e->key.keysym.sym;
  // Auto-repeat is NEVER a second choice: whoever wants to click twice
  // releases and presses again.
  if (e->key.repeat && keyOk(k)) return;
  if (waitingRelease && keyOk(k)) return;
  if (k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE ||
      e->key.keysym.scancode == NV_SCANCODE_BACK) { is_open = 0; return; }
  // While the request is in flight, OK does not repeat the write. The focus stays
  // the modal's and Back can always cancel the visual wait.
  //
  // AFTER it finishes, OK is OK again. Before it became "close" —
  // the modal kept its buttons on screen, responding to focus, and the only
  // effect of pressing them was vanishing. Added to the guard in apply() just above,
  // it was the visible half of the "does nothing" on the unmark button.
  if (op != CTX_OP_NONE && stateOp == CTX_PENDING) return;
  if (k == SDLK_LEFT && card_open_on()) { is_open = 0; return; }   // folded back to where it came from
  if (k == SDLK_UP)   { if (focus > 0) focus--; return; }
  if (k == SDLK_DOWN) { if (focus + 1 < nOps) focus++; return; }
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) { apply(); return; }
}

void ctx_update(float dt, Uint32 now) {
  int i;
  int current;
  if (!holdObserver) {
    SDL_AddEventWatch(observeHold, NULL);
    holdObserver = 1;
  }
  if (holdActive && now - holdSince >= NV_HOLD_MS) holdReady = 1;
  if (settings_animations_reduced())
    anim = is_open ? 1.0f : 0.0f;
  else
    anim = anim_spring(anim, is_open ? 1.0f : 0.0f, dt, NV_SPRING_SCREEN);
  card_open_step(anim);
  for (i = 0; i < CTX_MAX; i++)
    focusAnim[i] = settings_animations_reduced()
      ? (is_open && focus == i ? 1.0f : 0.0f)
      : anim_spring(focusAnim[i], is_open && focus == i ? 1.0f : 0.0f,
                  dt, NV_SPRING_FOCUS);

  current = indexCurrent();
  if (is_open && !itemCurrent()) { is_open = 0; return; }

  if (op != CTX_OP_NONE && stateOp == CTX_PENDING) {
    int new_one = opSimkl ? simkl_list_state() : trakt_op_state(op);
    if (new_one == CTX_CONFIRMED || new_one == CTX_CRASH) {
      stateOp = new_one;
      if (!mirrorApplied && itemCurrent()) {
        const CatItem *ci = itemCurrent();
        if (ci && new_one == CTX_CONFIRMED) {
          if (op == CTX_OP_LIST) {
            cat_set_in_list(current, intent);
            cat_set_in_list_imdb(opImdb, intent);
          } else {
            mirrorWatched(current, ci, intent);
          }
        }
        mirrorApplied = 1;
        // THE HOME HAS TO CHANGE ON THE SPOT.
        //
        // cat_history_set_id only touches the side history table, and
        // no row reads from it: whoever assembles the rows is discovery,
        // from what Trakt answered. Without this request the change only
        // showed up on the next cycle — the report's "I mark watched and the home does not
        // refresh, I have to leave and come back".
        //
        // desc_rebuild_rows reassembles WITHOUT NETWORK, from what is already in
        // memory; it is the same door that the row-limit change uses.
        desc_rebuild_rows();
        build();
      }
      // Removal through the panel confirmed: the menu leaves and the list, which has already
      // reassembled by the revision, keeps the focus on the next row. Failed: the
      // menu stays, with the "Nao foi possivel" of the subtitle.
      if (closeToConfirm) {
        if (new_one == CTX_CONFIRMED) is_open = 0;
        closeToConfirm = 0;
      }
    }
  }
}

// POINTER (#99): hovering over an option focuses it (the same variable as
// up/down); the click is OK. Clicking outside the card closes, like Back.
static void pointerCtxOption(int i, int b) { (void)b; if (i >= 0 && i < nOps) focus = i; }
static void pointerCtxOutside(int a, int b) { (void)a; (void)b; is_open = 0; }

// Where each line is, and how much of the old and new ones shows. Returns the height the
// card has now on its way to `alt`.
static float stepLines(float alt, float a, Uint32 now) {
  // An answer can take a line away ("Mark as watched"): the card closes on it
  // instead of being another card on the next frame.
  // Its line fades where it was while the ones below it close the gap.
  { static float altShown, altVel;
    static Uint32 altEm;
    float leaving = 0.0f;     // how much of a leaving line still shows
    float ms = altEm ? (float)(now - altEm) : 1000.0f;
    int settled = ms > 100.0f || (is_open && a < 0.5f) || settings_animations_reduced();
    if (ms > 33.0f) ms = 33.0f;
    for (int act = 0; act < OP_N; act++) {
      int j = 0;
      while (j < nOps && ops[j].action != act) j++;
      if (j >= nOps && lineOf[act].a > leaving) leaving = lineOf[act].a;
    }
    if (settled) { altShown = alt; altVel = 0.0f; }
    else if (leaving < 0.35f) altShown = anim_spring2(&altVel, altShown, alt, ms / 1000.0f, 20.0f);
    for (int act = 0; act < OP_N; act++) {
      int j = 0;
      while (j < nOps && ops[j].action != act) j++;
      if (j < nOps) {
        if (settled || lineOf[act].a <= 0.0f) lineOf[act].at = (float)j;
        else if (leaving < 0.35f) lineOf[act].at = anim_spring(lineOf[act].at, (float)j, ms / 1000.0f, NV_SPRING_FOCUS);
        lineOf[act].rot = ops[j].rot;
      }
      lineOf[act].a = settled ? (j < nOps ? 1.0f : 0.0f)
                    : anim_clamp(lineOf[act].a + (j < nOps ? ms : -ms) / 130.0f, 0.0f, 1.0f);
    }
    altEm = now ? now : 1u;
    return altShown; }
}

// THE SAME LINES ON THE OPEN CARD (card_open.h): a word, and how it stands.
static void lineWords(int act, const CatItem *ci, const char **name, const char **value, int *warn) {
  int mine = stateOp && ((act == OP_LIST && op == CTX_OP_LIST) || (act == OP_WATCHED && op == CTX_OP_HISTORY));
  int film = !strcmp(ci->kind, "movie");
  *name = ""; *value = ""; *warn = 0;
  switch (act) {
    case OP_DETAILS: *name = "Title page"; *value = "Open"; break;
    case OP_LIST:
      *name = "Library";
      *value = titleSaved(ci) ? "Saved" : "Not saved";
      if (mine && stateOp == CTX_PENDING) *value = intent ? "Saving..." : "Taking it off...";
      // The list on this TV is written first and is never the part that fails.
      else if (mine && stateOp == CTX_CRASH) { *value = opSimkl ? "Only on this TV, not on Simkl" : "Only on this TV, not on Trakt"; *warn = 1; }
      else if (mine && noticeOp) { *value = "Only on this TV, not on Simkl"; *warn = 1; }
      break;
    case OP_WATCHED:
      *name = "Watched";
      *value = historyOf(ci) == 1 ? "Yes" : "No";
      if (mine && stateOp == CTX_PENDING) *value = intent ? "Yes" : "No";
      else if (mine && stateOp == CTX_CRASH) { *value = "Trakt didn't answer"; *warn = 1; }
      break;
    case OP_REMOVE_RESUME: *name = "Continue Watching"; *value = "Take it off"; break;
    case OP_DROP: *name = givenUp(ci) ? "Dropped" : "Drop show"; *value = givenUp(ci) ? "Bring it back" : "Until you play it again"; break;
    case OP_RECOMMEND: *name = "Recommend"; *value = "To a friend"; break;
    case OP_RATE: {
      int how = trakt_rating_state(ci->imdb, ci->kind);
      *name = "Rating";
      *value = ratingWords(trakt_rating(ci->imdb, ci->kind));
      if (how == TRAKT_RATING_WAITS) {
        static char n[48];
        snprintf(n, sizeof n, i18n("%s, not on Trakt yet"), i18n(*value));
        *value = trakt_rating(ci->imdb, ci->kind) ? n : "Still rated on Trakt"; *warn = 1;
      } else if (how == TRAKT_RATING_REFUSED) { *value = "Trakt didn't take it"; *warn = 1; }
      break; }
    case OP_QUEUE: *name = "Play next"; *value = queue_has(ci->imdb) ? "In the queue" : "Off"; break;
    case OP_OF_START: *name = "Start over"; *value = "From the beginning"; break;
    case OP_DISMISS: *name = "Not tonight"; *value = "Take it off"; break;
    case OP_REMIND: *name = "Reminder"; *value = (film ? titleSaved(ci) : schedule_reminder(ci->imdb)) ? "On" : "Off"; break;
    default: break;
  }
}

static int cardAction[OP_N];
static void cardTarget(int i, GfxRect r) {
  int j;
  for (j = 0; j < nOps; j++)
    if (ops[j].action == cardAction[i]) pointer_target(r.x, r.y, r.w, r.h, pointerCtxOption, NULL, j, 0);
}
static void drawCard(const CatItem *ci, float a, Uint32 now) {
  static Uint32 last;
  static float place;            // how many lines the card is tall for
  float ms = last && now - last < 100u ? (float)(now - last) : 0;
  int fresh = !last || now - last >= 100u, act, j, n = 0;
  CardLine v[OP_N];
  last = now ? now : 1u;
  place = stepLines((float)nOps * 100.0f, a, now) / 100.0f;
  for (act = 0; act < OP_N; act++) {
    const char *name, *value;
    int warn;
    for (j = 0; j < nOps && ops[j].action != act; j++) {}
    if (j < nOps && is_open) {   // on its way out it keeps what it said
      lineWords(act, ci, &name, &value, &warn);
      if (fresh || lineOf[act].a <= 0 || lineOf[act].name != name) { snprintf(lineOf[act].value, sizeof lineOf[act].value, "%s", value); lineOf[act].mix = 1; }
      else if (strcmp(value, lineOf[act].value)) {
        snprintf(lineOf[act].was, sizeof lineOf[act].was, "%s", lineOf[act].value);
        snprintf(lineOf[act].value, sizeof lineOf[act].value, "%s", value);
        lineOf[act].mix = 0;
      }
      lineOf[act].name = name;
      lineOf[act].warn = warn;
    }
    lineOf[act].mix = anim_ramp(lineOf[act].mix, 1, ms / 1000.0f, 180);
    if (lineOf[act].a <= 0 || !lineOf[act].name) continue;
    cardAction[n] = act;
    v[n++] = (CardLine){ lineOf[act].name, lineOf[act].value, lineOf[act].was, lineOf[act].mix, lineOf[act].at,
                         anim_smooth(lineOf[act].a), j < nOps ? focusAnim[j] : 0, lineOf[act].warn };
  }
  if (is_open) txt_boost(6);
  if (is_open && a > .5f && pointer_active()) {
    GfxRect p = card_open_rect();
    pointer_target(0, 0, NV_SCREEN_W, NV_SCREEN_H, NULL, pointerCtxOutside, 0, 0);
    pointer_target(p.x, p.y, p.w, p.h, NULL, NULL, 0, 0);
  }
  card_open_draw(ci, v, n, place, a, op == CTX_OP_NONE && !is_open, is_open && pointer_active() ? cardTarget : NULL);
}

#define CTX_RING_MS 180u   // a press shorter than this is a tap
void ctx_draw(Uint32 now) {
  const CatItem *ci;
  const char *states[2];
  const char *message = NULL;
  float a = anim, alt, x, y;
  int i, nStates = 1;
  // The ring is for a press that is being HELD: shown from the first frame it
  // flashed at the bottom of the screen on every plain OK.
  { static float ringA, ringP;
    static Uint32 ringEm;
    float ms = ringEm && now - ringEm < 200u ? (float)(now - ringEm) : 16.0f;
    int on = !is_open && holdActive && now - holdSince >= CTX_RING_MS;
    if (!ringEm || now - ringEm >= 200u) ringA = 0.0f;
    ringEm = now ? now : 1u;
    if (on) ringP = (float)(now - holdSince - CTX_RING_MS) / (float)(NV_HOLD_MS - CTX_RING_MS);
    ringA += (on ? ms : -ms) / 120.0f;
    ringA = ringA < 0.0f ? 0.0f : ringA > 1.0f ? 1.0f : ringA;
  if (ringA > 0.0f) {
    float p = ringP;
    // The center follows the Saved panel when the press happens on it.
    float cx = hintCx >= 0.0f ? hintCx : NV_SCREEN_W * 0.5f;
    GfxRect ring = { cx - 24.0f, NV_SCREEN_H - 124.0f, 48.0f, 48.0f };
    if (p < 0.0f) p = 0.0f;
    if (p > 1.0f) p = 1.0f;
    gfx_ring(ring, 0.5f, 5.0f, 0.78f, 0.84f, 0.96f, 0.28f * ringA);
    gfx_ring_progress(ring, 5.0f, p, 0.92f, 0.94f, 1.0f, 0.98f * ringA);
  } }
  if (a < 0.01f) return;
  ci = itemCurrent();
  // While the card fades out it stays the card of the title it was opened for:
  // "Remove from Continue Watching" puts the next title under the same index.
  { static CatItem shown;
    if (is_open && ci) { if (strcmp(shown.imdb, ci->imdb)) shown = *ci; }
    else if (!is_open && shown.imdb[0]) ci = &shown; }
  if (!ci) return;
  if (card_open_on()) { drawCard(ci, a, now); return; }
  if (stateOp == CTX_PENDING)
    message = op == CTX_OP_LIST ? "Updating library..."
                                        : (intent ? "Marking as watched..."
                                                    : "Marking as unwatched...");
  else if (stateOp == CTX_CONFIRMED)
    message = op == CTX_OP_LIST ? "Library updated"
                                        : (intent ? "Marked as watched"
                                                    : "Marked as unwatched");
  else if (stateOp == CTX_CRASH)
    // The list on this TV is written first and is never the part that fails.
    message = op != CTX_OP_LIST ? "Could not update Trakt. Try again."
            : opSimkl ? "Saved on this TV, but not on Simkl."
                      : "Saved on this TV, but not on Trakt.";
  if (stateOp == CTX_CONFIRMED && op == CTX_OP_LIST && noticeOp)
    message = noticeOp;

  states[0] = titleSaved(ci) ? "In Saved" : "Not in Saved";
  if (!strcmp(ci->kind, "movie") || !strcmp(ci->kind, "series")) {
    states[1] = historyOf(ci) == 1 ? "Watched"
                 : historyOf(ci) < 0 && ci->progress > 0 ? "Progress saved"
                 : "Not watched";
    nStates = 2;
  }

  { GfxRect screen = { 0, 0, NV_SCREEN_W, NV_SCREEN_H };
    gfx_color(screen, 0.0f, 0, 0, 0, 0.72f * a); }

  // NINE ROWS DON'T FIT at full height (Resume now card with Trakt and a
  // recommend service): past 7 the rows tighten so the card stays on screen.
  float line = nOps > 7 ? 62.0f : CTX_LINE, gapL = nOps > 7 ? 10.0f : CTX_GAP;
  alt = CTX_PAD * 2.0f + CTX_CAB +
        (float)nOps * (line + gapL) - gapL + CTX_FOOTER;
  alt = stepLines(alt, a, now);
  if (is_open) txt_boost(6);   // a line that changes its words is never empty
  x = (NV_SCREEN_W - CTX_W) * 0.5f;
  y = (NV_SCREEN_H - alt) * 0.5f;
  if (is_open && a > 0.5f && pointer_active()) {
    pointer_target(0, 0, NV_SCREEN_W, NV_SCREEN_H, NULL, pointerCtxOutside, 0, 0);
    pointer_target(x, y, CTX_W, alt, NULL, NULL, 0, 0);
  }
  // Rises from the bottom as it appears, like the app's other sheets.
  y += (1.0f - a) * 40.0f;

  // FLOATING CARD (the sidebar's "new look", owner, 21/09/2026):
  // truly 28 px corners (radius normalized by the shorter side, otherwise the
  // corner changes with the number of options), translucent background and ONE diffuse light in
  // the accent color coming in from the upper left corner, pinned to the card's
  // corners (GFX_LIGHT). With the full-screen veil already paid for, it is the last
  // big layer here — and it measures the card, not the screen.
  float ar_, ag_, ab_; settings_accent(&ar_, &ag_, &ab_);
  { GfxRect p = { x, y, CTX_W, alt };
    float smaller = alt < CTX_W ? alt : CTX_W, radius = 28.0f / smaller;
    gfx_color(p, radius, 0.055f, 0.058f, 0.068f, 0.94f * a);
    gfx_light_corner(p, radius, CTX_W * 0.1f, -CTX_W * 0.1f, CTX_W * 0.65f, ar_, ag_, ab_, 0.22f * a); }

  { TxtLine t = txt_line(TXT_CAPTION2, "SELECTED TITLE", 174, 178, 188, 255);
    txt_draw_alpha(t, x + CTX_PAD, y + CTX_PAD, a * 0.95f); }
  { TxtLine t = txt_line_cut(TXT_HEADLINE, ci->title_text, 245, 248, 255, 255,
                                 CTX_W - CTX_PAD * 2.0f);
    txt_draw_alpha(t, x + CTX_PAD, y + CTX_PAD + 28.0f, a); }
  { const char *subtitle = message ? message : "Title options";
    TxtLine t = txt_line(TXT_DET_META2, subtitle, 150, 154, 163, 255);
    txt_draw_alpha(t, x + CTX_PAD, y + CTX_PAD + 70.0f, a * 0.9f); }

  // THE STATE BADGES COME FROM THE TABLE (badges.h) and HAVE A HIERARCHY: the
  // POSITIVE state ("Na biblioteca", "Assistido") lights up in accent at 18 %; the
  // negative or unknown one ("Fora da biblioteca", "Historico nao
  // consultado") is gray with muted text. Before they were two identical gray
  // pills and the person had to READ to know whether the title was already theirs.
  { float sx = x + CTX_PAD;
    float sy = y + CTX_PAD + 106.0f;
    int history = historyOf(ci);
    for (i = 0; i < nStates; i++) {
      int positive = i == 0 ? titleSaved(ci) : history == 1;
      // "Progresso salvo" is the only state neither positive nor negative: neutral.
      int weak = i == 0 ? !titleSaved(ci) : !(history < 0 && ci->progress > 0);
      sx += badge_draw(sx, sy, states[i],
                           positive ? BADGE_HIGHLIGHT : weak ? BADGE_ERASED : BADGE_NEUTRAL,
                           a) + BADGE_GAP;
    } }

  // The leaving line first (i < 0), under the ones that move over it.
  for (int n = 0; n < OP_N + nOps; n++) {
    int act = n < OP_N ? n : ops[n - OP_N].action;
    i = n < OP_N ? -1 : n - OP_N;
    if (i < 0) {
      int j = 0;
      while (j < nOps && ops[j].action != act) j++;
      if (j < nOps || lineOf[act].a <= 0.0f) continue;
    }
    float by = y + CTX_PAD + CTX_CAB + lineOf[act].at * (line + gapL);
    float aLine = a * anim_smooth(lineOf[act].a);
    GfxRect r = { x + CTX_PAD, by, CTX_W - CTX_PAD * 2.0f, line };
    float f = i < 0 ? 0.0f : focusAnim[i];
    if (i >= 0 && is_open && a > 0.5f)
      pointer_target(r.x, r.y, r.w, r.h, pointerCtxOption, NULL, i, 0);
    // The menu used its own pill: 86px, fixed gray, TXT_PLR_BODY and a
    // hand-drawn arrow. That made the actions look like they were from another screen. The
    // shared component concentrates height, radius, light, accent and legible ink;
    // here it only receives the option as a left-aligned primary action.
    // THE ICON SAYS WHAT THE OPTION DOES before the person reads — the same PNGs
    // as the round buttons of the title screen (gfx.h), so the menu and the detail
    // speak the same vocabulary: arrow = open, "+"/eye = library,
    // crossed/open eye = history, hidden = remove from the row, plane =
    // recommend.
    const char *icon = "avancar";
    switch (act) {
      case OP_LIST:     icon = titleSaved(ci) ? "check" : "mais"; break;
      case OP_WATCHED: icon = historyOf(ci) == 1
                                 ? "naovisto" : "visto"; break;
      case OP_REMOVE_RESUME: icon = "oculto"; break;
      case OP_DROP: icon = givenUp(ci) ? "plr_rotate-ccw" : "plr_x"; break;
      case OP_OF_START: icon = "plr_rotate-ccw"; break;
      case OP_DISMISS: icon = "plr_x"; break;
      case OP_RECOMMEND: icon = "recomendar"; break;
      case OP_RATE: icon = "aj_star"; break;
      case OP_REMIND: icon = "sino"; break;
      case OP_QUEUE: icon = queue_has(ci->imdb) ? "check" : "aj_list-checks"; break;
      default: break;
    }
    button_pill(r, lineOf[act].rot, icon, f, 1, 1, aLine);
  }
}
