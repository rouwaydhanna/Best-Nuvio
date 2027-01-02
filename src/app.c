#include "sub_pref.h"
#include "sub_memo.h"
#include "queue.h"
#include "restriction.h"
#include "watch_service.h"
#include "trakt_watched.h"
#include "trakt_ratings.h"
// Screen router.
//
// Before this, main.c chose between home and detail with an if. With menu,
// search, library, settings and player, that if would become a tangle where
// each screen must know about the others — and the "who eats the key" rule
// would be spread over six files. Here there is one CURRENT screen and a single
// priority order, written in one place.
//
// Order of who gets the D-pad, top to bottom:
// 1. player  — covers the whole screen
// 2. detail  — layer over the current screen
// 3. menu    — layer over the current screen
// 4. the current screen (home, search, library or settings)
#include "pointer.h"
#include "page_trailer.h"
#include "app.h"
#include "eyes.h"
#include "crash.h"
#include "log.h"
#include "addons_ui.h"
#include "login.h"
#include "session.h"
#include "profiles.h"
#include "profile_picker.h"
#include "sync.h"
#include "trakt_auth.h"
#include "simkl_auth.h"
#include "simkl.h"
#include "lists.h"
#include "text.h"
#include "tex_cache.h"
#include "hero_art.h"
#include "art_choice.h"
#include "see_all.h"
#include "guide.h"
#include "guide_reminder.h"   /* aviso do lembrete de programa do guia */
#include "epg.h"
#include "posplay.h"
#include "ctxmenu.h"
#include "milestone.h"
#include <string.h>
#include "home.h"
#include "trailer.h"
#include "screensaver.h"
#include "detail.h"
#include "okkey.h"
#include "menu.h"
#include "search.h"
#include "discover.h"
#include "showcase.h"
#include "find.h"
#include "field.h"
#include "phone_card.h"
#include "live_add.h"
#include "live_title.h"
#include "truehd_card.h"
#include "dolby_card.h"
#include "nord.h"
#include "nord_card.h"
#include "trusted.h"
#include "nord_down.h"
#include "opening.h"
#include "yours.h"
#include "keyboard.h"
#include "library.h"
#include "explore.h"
#include "schedule_ui.h"
#include "schedule.h"
#include "dropped.h"
#include "arrival.h"
#include "schedule_notice.h"
#include "profile.h"
#include "saved.h"
#include "account_lib.h"
#include "recommend.h"
#include "rec_send.h"
#include "saved_panel.h"
#include "saved_intro.h"
#include "whatsnew.h"
#include "whatsnew11.h"
#include "whatsnew12.h"
#include "whatsnew13.h"
#include "whatsnew131.h"
#include "whatsnew132.h"
#include "whatsnew133.h"
#include "whatsnew134.h"
#include "whatsnew139.h"
#include "whatsnew1312.h"
#include "whatsnew142.h"
#include "whatsnew148.h"
#include "telemetry.h"
#include "notices.h"
#include "backup.h"
#include "devmode.h"
#include "data.h"
#include "rows.h"
#include "undo.h"
#include "rec_intro.h"
#include "update.h"
#include "pip_intro.h"
#include "social.h"
#include "settings.h"
#include "anim.h"
#include "diagnostics.h"
#include "debrid.h"
#include "player.h"
#include "streams.h"
#include "fake_sources.h"
#include "plugins.h"
#include "stalker.h"
#include "xtream.h"
#include "source_pref.h"
#include "stall_watch.h"
#include "source_notice.h"
#include "video.h"
#include "addons.h"
#include "lang.h"
#include "discovery.h"
#include "series_alias.h"
#include "next.h"
#include "source_cache.h"
#include "trakt.h"
#include "progress.h"
#include "sync_progress.h"
extern int trakt_watched_kind(const char *imdb, const char *kind, int mark);
#include "watched.h"
#include "tracks.h"
#include "langs.h"
#include "episodes.h"
#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <time.h>

// A debrid link expires in minutes; one minute is enough slack for the user to
// press Play right after opening the title without paying for another search.
#define NV_LINK_VALID_MS 60000
// A URL can answer the probe fine and still hang when the player opens the real
// content. Movies don't go through the channel watchdog, so without this
// deadline the screen stays on "loading" forever and the person has to open the
// sheet and pick another source by hand.
#define VOD_SOURCE_DEADLINE_MS 30000
#define VOD_SOURCE_BUFFER_MS 30000
// HOW MANY SOURCES AUTOPLAY HANDS TO THE PLAYER IN ONE PLAYBACK: the first plus
// the ones from "Another source if it fails" in Settings. Up to 1.4.3 it was a
// fixed 8, and each one is one more file on the debrid account (issue #130).
#define VOD_SOURCE_MAX_ATTEMPTS (1 + settings_source_refill())

// Watch queue hand-over (queue.c): the title to open next and whether binge
// mode should press play once its page is open.
static char queueOpen[32];
static int  queuePlay;

// TEST HOOK: "abrir:tt0121955" in /tmp/nuvio-key (main.c) opens the title the
// same way as a recommendation or notice — without arrowing to it. Getting to
// South Park via search with the on-screen keyboard is dozens of keys; here
// it's one line.
static char openTest[64];
void app_open_title(const char *imdb) {
  snprintf(openTest, sizeof openTest, "%s", imdb ? imdb : "");
}

static int waitingSource;
static Screen_ profileBackScreen;
static int profileSwapByBar;
// Episode the "Continue watching" card ANNOUNCED when OK asked to play (issue
// #93). Armed in the home_asked_play branch and consumed by the
// detail_asked_play branch, instead of episodeTarget — which at this moment
// doesn't have the episode list yet nor the "next" that resume_draw computed to
// draw the card.
static int cwPlayT, cwPlayE;
static pthread_t threadSource;
static int threadSourceLive;                  // 0 = channel chose without the thread
static _Atomic int sourceChosen = -2;   // release/acquire entre verificacao e UI
// Stalker's create_link blocks on the network. The request carries a copy of
// the id; no network thread reads player_id_channel(), which can change during
// a zap.
static _Atomic unsigned stalkerGen;
enum { FJOB_IDLE, FJOB_RUNNING, FJOB_DONE };
enum { FJOB_NONE, FJOB_ADDON, FJOB_CHANNEL, FJOB_STALKER };
typedef struct {
  _Atomic int state;
  int kind;
  int renewing;
  int result;
  Uint32 deadline;
  unsigned gen;
  char id[80];
  char url[4096];
} SourceJob;
static SourceJob sourceJob;
static unsigned sourceRequestGen;
static int sourcePendingKind;
static int sourcePendingRenewing;
static unsigned sourcePendingGen;
static char sourcePendingId[80];
static int stalkerRenewing;

// CHANNEL WATCHDOG. Checking each source (stream_first_good) costs up to ~20 s
// with dead candidates — measured in the log: 4 of them hit the timeout and the
// channel opened after 19 s of "loading". For live TV the addon list is already
// curated (FrostView sends FHD/HD/SD in order), so the channel goes STRAIGHT to
// the first source and this pair watches: if it didn't open in ~12 s or the
// player flagged an error, try the next in the list without asking the owner.
// The sheet was opened with a player WAITING for a source
// (settings_source_manual). It answers one question: if it closes without a
// choice, who tells the player? Without this, leaving the sheet with Back would
// leave the screen on "loading" forever — the source request was already
// consumed and nobody else would come.
static int    sheetToPlay;
// How many link renewals in a row a portal channel gets before it becomes an
// error. Three: an expired link renews on the first; a portal that's down fails
// all three and stops trying in ~36 s instead of never.
#define CHANNEL_STALKER_ATTEMPTS 3
static int    stalkerAttempts;
static int    channelSourceIdx = -1;         // index in the stream list, -1 = none
static Uint32 channelSourceSince;            // when the current source was requested
// Only autoplay uses the fallback. A manual choice is an explicit decision by
// the owner and must not be swapped for another source behind the screen.
static int    sourceVODAuto;
static int    sourceVODAttempts;
static int    sourceVODFakes;           // skipped for being too short
#define VOD_FAKES_MAX 8
static int    sourceVODDubs;            // skipped for having no audio in the wanted language
static int    sourceVODDub = -1;        // the first of those, in case nothing else plays
static unsigned sourceVODDubGen;        // and the list it was in
#define VOD_DUBS_MAX 2
static Uint32 sourceVODSince;
static int    sourceNoticeCard;         // the card on screen is about a source that played a notice
static int    sourceVODHeavy;           // left for stopping to load again and again
static void clearSourceVOD(void);
static void liveFilmStep(int opened, int fetching);
#define CHANNEL_SOURCE_DEADLINE_MS 12000
// SHORT DEADLINE for a source that ALREADY PROVED bad. The playlist check
// (stream_channel_first_live) classifies each candidate before playing; when
// the chosen one is only "mute" — didn't return the playlist in 3 s — giving it
// the same 12 s as a healthy source stacks wait on wait. MEASURED on the LG on
// a
// dead channel: 3 s of checking + 12 s of watchdog PER SOURCE. The 12 s still
// apply to the LIVE source, which is what they exist to
// serve: a heavy 4K channel legitimately takes that long to open.
#define CHANNEL_SOURCE_DEADLINE_CHANGES_MS 4000
// STALL AFTER OPENING. A live channel with 12 s of frozen picture has already
// lost — unlike a movie, there's nothing to recover by waiting: what passed,
// passed. The number is the same as the opening deadline on purpose, and for
// the same scale reason: a network spike that refills the buffer ends LONG
// before that, so what survives 12 s isn't a spike, it's a dead source. Going
// lower risks switching source on a hiccup that would have passed.
#define CHANNEL_LOCK_MS 12000
#define CHANNEL_OPENS_CEILING_MS 45000   // with a full buffer and no frame; see the watchdog

static ProfileData profilePending;
static int profileSuccess;
static _Atomic int profileLoad; // 0=ocioso, 1=rede, 2=snapshot pronto
static _Atomic unsigned profileGen = 1;
static pthread_mutex_t profileLock = PTHREAD_MUTEX_INITIALIZER;
typedef struct { unsigned gen; int profile; char account[96]; } ProfileRequest;
static void *loadProfile(void *u) {
  ProfileRequest *request=u;
  ProfileData new_one={0};
  int success=trakt_profile(&new_one);
  pthread_mutex_lock(&profileLock);
  // An account/profile switch invalidates the answer. The worker finishes, but
  // never publishes an old identity or leaves a stale snapshot in the queue.
  if(request->gen==atomic_load_explicit(&profileGen,memory_order_acquire) &&
     atomic_load_explicit(&profileLoad,memory_order_relaxed)==1 && session_logged_in() &&
     profiles_active()==request->profile && !strcmp(session_user(),request->account)){
    profileSuccess=success;
    profilePending=new_one;
    atomic_store_explicit(&profileLoad,2,memory_order_release);
  }
  pthread_mutex_unlock(&profileLock);
  free(request);
  return NULL;
}
static void invalidateProfile(void) {
  atomic_fetch_add_explicit(&profileGen,1,memory_order_acq_rel);
  atomic_store_explicit(&profileLoad,0,memory_order_release);
  pthread_mutex_lock(&profileLock);memset(&profilePending,0,sizeof profilePending);profileSuccess=0;pthread_mutex_unlock(&profileLock);
  profile_set_data(NULL);
}
static void requestProfile(void) {
  pthread_t t;
  int expected = 0;
  ProfileRequest *request;
  profile_set_loading(1);
  if (!atomic_compare_exchange_strong(&profileLoad, &expected, 1)) return;
  request=calloc(1,sizeof *request);
  if(!request){atomic_store(&profileLoad,0);profile_set_error("Could not start the search. Try again.");return;}
  request->gen=atomic_load_explicit(&profileGen,memory_order_acquire);
  request->profile=profiles_active();
  snprintf(request->account,sizeof request->account,"%s",session_user());
  if (pthread_create(&t, NULL, loadProfile, request) == 0) pthread_detach(t);
  else { free(request); atomic_store(&profileLoad,0); profile_set_error("Could not start the search. Try again."); }
}

// THE SETUP CAME BACK from the copy that survives a reinstall (backup.h), right after the
// sign-in: what was read while nobody was signed in is read again. Everything else reads
// its file the first time it is needed, which is after this. The list is what the app opened
// on the sign-in screen, watched with strace; the walk "reinstall" plays the whole of it.
static void setupBack(void) {
  int p = profiles_active();
  settings_dir(data_dir());
  player_dir(data_dir());
  row_set_profile(0);         row_set_profile(p);
  source_pref_set_profile(0); source_pref_set_profile(p);
  art_pick_set_profile(0);    art_pick_set_profile(p);
  saved_reload();
  dropped_reload();
  schedule_reload();
  notices_reload();
  lst_start();
  restriction_load(p);
  queue_load(p);
  sub_pref_load(p);
  sub_memo_load(p);
  settings_sync_rating();
  trakt_auth_load_profile(p);
  simkl_auth_load_profile(p);
}

// The check makes one request per candidate source and blocks; on its own
// thread the screen keeps 60 fps showing "Opening source".
static void *chooseSource(void *u) {
  SourceJob *job = u;
  // Up to 8: in a typical list of 12, the first ones are usually from the same
  // provider and fail together when the file isn't cached. Testing few returned
  // "no source works" with good sources just ahead. It's 8 AT MOST and one at a
  // time, stopping at the first that works; with "First in list" streams.c
  // reduces it to 1 (issue #130).
  job->result = stream_first_good(8);
  atomic_store_explicit(&job->state, FJOB_DONE, memory_order_release);
  return NULL;
}
// THE SAME FOR CHANNELS, off the drawing thread. stream_channel_first_live
// creates the probe threads and JOINS them — and it was called straight from the
// drawing loop: every channel opened in the guide cost up to CHANNEL_DEADLINE_S
// (3 s) of frozen screen, measured on the owner's C9 (21/09/2026: `upd=3012` on
// every channel, "the guide keeps freezing"). The watchdog deadline is decided
// here too, with the chosen one's class, and read by the loop when sourceChosen
// stops being -2.
static Uint32 channelSourceDeadline;
static void *chooseSourceChannel(void *u) {
  SourceJob *job = u;
  int e;
  e = stream_channel_first_live(8);
  job->deadline = (e >= 0 && !stream_channel_deadline_long(e))
                  ? CHANNEL_SOURCE_DEADLINE_CHANGES_MS : CHANNEL_SOURCE_DEADLINE_MS;
  // -1 only happens when ALL answered saying they have no segment. Then there's
  // nothing to try, but the first in the list with the watchdog is still better
  // than an error screen with no attempt.
  if (e < 0) e = stream_auto();
  job->result = e;
  atomic_store_explicit(&job->state, FJOB_DONE, memory_order_release);
  return NULL;
}
static void *chooseSourceStalker(void *u) {
  SourceJob *job = u;
  char url[4096];
  int ok = stalker_resolve(job->id, url, sizeof url);
  // The worker publishes only in its job. The consumer checks the generation
  // and id after the acquire; no stale answer touches the current session's
  // mailbox.
  snprintf(job->url, sizeof job->url, "%s", ok ? url : "");
  job->result = ok ? 0 : -1;
  atomic_store_explicit(&job->state, FJOB_DONE, memory_order_release);
  return NULL;
}
static unsigned newGenSource(void) {
  return atomic_fetch_add_explicit(&stalkerGen, 1, memory_order_acq_rel) + 1;
}
static void clearSourcePending(void) {
  sourcePendingKind = FJOB_NONE;
  sourcePendingRenewing = 0;
  sourcePendingGen = 0;
  sourcePendingId[0] = 0;
}
static void clearSourceVOD(void) {
  sourceVODAuto = 0;
  sourceVODAttempts = 0;
  sourceVODFakes = 0;
  sourceVODHeavy = 0;
  sourceVODDubs = 0; sourceVODDub = -1;
  sourceVODSince = 0;
  sourceNoticeCard = 0;
}
static int startSourceJob(int kind, unsigned gen, const char *id, int renewing) {
  SourceJob *job = &sourceJob;
  if (threadSourceLive || atomic_load_explicit(&job->state, memory_order_acquire) != FJOB_IDLE)
    return 1; // single-flight: the caller schedules and polling starts afterwards
  job->kind = FJOB_NONE;
  job->renewing = 0;
  job->result = -1;
  job->deadline = 0;
  job->gen = 0;
  job->id[0] = 0;
  job->url[0] = 0;
  job->kind = kind;
  job->renewing = renewing;
  job->gen = gen;
  if (id) snprintf(job->id, sizeof job->id, "%s", id);
  atomic_store_explicit(&job->state, FJOB_RUNNING, memory_order_release);
  stream_check_stop(0);
  if (pthread_create(&threadSource, NULL,
                     kind == FJOB_STALKER ? chooseSourceStalker :
                     kind == FJOB_CHANNEL ? chooseSourceChannel : chooseSource,
                     job) != 0) {
    atomic_store_explicit(&job->state, FJOB_IDLE, memory_order_release);
    return -1;
  }
  threadSourceLive = 1;
  return 0;
}
static int requestSourceJob(int kind, unsigned gen, const char *id, int renewing) {
  int r = startSourceJob(kind, gen, id, renewing);
  if (r == 1) {
    sourcePendingKind = kind;
    sourcePendingRenewing = renewing;
    sourcePendingGen = gen;
    snprintf(sourcePendingId, sizeof sourcePendingId, "%s", id ? id : "");
    return 1;
  }
  if (r < 0) return -1;
  return 0;
}
#include "catalog.h"
#include "gfx.h"
#include "catalog.h"
#include "layout.h"
#include "art_swap.h"
#include "alerts.h"
#include "island.h"
#include "live_tv.h"
#include <stdio.h>

static Screen_ screen = SCREEN_HOME;
static int quit = 0;
static int askAgain;       // the sources of the open title: nobody could be reached when they were asked for
static int leftByUp;       // CIMA no limite superior entrega foco ao menu
// Where the BLUE key opens "Saved": every page, not only Home (2.0.3, Roro). A title
// page, the player, a question or typing on top keep the key to themselves.
static int panelHere(void) {
  return !player_is_open() && !detail_is_open() && !keyboard_is_open() &&
         screen != SCREEN_LOGIN && screen != SCREEN_CHOICE_PROFILE && screen != SCREEN_DIAGNOSTICS && screen != SCREEN_LIVE &&
         !(screen == SCREEN_SETTINGS && settings_modal_is_open()) &&
         !(screen == SCREEN_ADDONS && addons_ui_modal_is_open());
}
// The bar is a navigation layer, but it must not fight the TV Guide or a
// minimized channel. Keeping the rule here stops each screen from inventing its
// own notion of PiP/Guide.
static int sidebar_allowed(void) {
  return screen != SCREEN_GUIDE && (!player_mini_active() || player_mini_film());
}
// profiles_active() at the moment the picker screen opened. It answers one
// question: did the person SWITCH profile, or confirm the same one? Now that the
// screen shows on every startup, confirming the same profile is the common case —
// and reloading (invalidating Trakt, reapplying settings, a whole sync cycle of
// ~8 requests) on a profile that didn't change would mean paying the switch price
// on every app launch.
static int profileBefore = 1;
// The choice finishes first; Home only becomes visible after this profile's
// resume has gone through the metadata addon (or the network deadline).
static int enteringProfile;
static Uint32 enteringProfileEm;

// The detail page needs the REAL rectangle the card came from so the flight
// starts there. Each screen that opens a title gives its own; when none does
// (menu, or an index from outside), it falls back to the whole screen.
// Open page being re-identified: see swapOfTitleIfRequested.
static char resolvingId[48];
static void openTitle(const HomeItem *it) {
  const CatItem *c;
  if (!it || !it->art_img) return;
  c = cat_item(it->idx_);
  if (c) {
    CatItem edit = *c;
    if (series_alias_apply(&edit)) {
      cat_update_item(it->idx_, &edit);
      c = cat_item(it->idx_);
    }
  }
  // ITEM WITH ID "tmdb:<n>" — a search result from a TMDB addon (the owner,
  // 20/09/2026: "some search titles open with no art or info at all"). The
  // detail page asks Cinemeta for everything by imdb, and
  // /meta/series/tmdb:456.json answers 404: no seasons, no episodes, addons
  // with no sources. Resolving via TMDB/Cinemeta continues in the background,
  // but the detail page already opens with the result's art. If that lookup
  // fails, OK still has to show the chosen title.
  if (c && !c->imdbSource[0] &&
      (!strncmp(c->imdb, "tmdb:", 5) ||
       (strncmp(c->imdb, "tt", 2) && c->tmdb > 0)) && desc_key_tmdb() &&
      desc_key_tmdb()[0] && !desc_title_fetching()) {
    desc_request_title_tmdb(c->tmdb > 0 ? c->tmdb : atol(c->imdb + 5),
                           !strcmp(c->kind, "series") ? "tv" : "movie");
    snprintf(resolvingId, sizeof resolvingId, "%s", c->imdb);
  }
  detail_open(it);
}

static void openByIndex(int i) {
  const CatItem *c = cat_item(i);
  if (!c || (!c->backdrop[0] && !c->poster[0])) return;
  HomeItem it;
  GfxRect all = { 0, 0, NV_SCREEN_W, NV_SCREEN_H };
  // `it` is on the STACK and this function filled every field EXCEPT the index
  // — which went as garbage. Since the library and search open through here,
  // any title chosen there led to the same movie. Home didn't suffer because it
  // hands over the whole HomeItem, index included.
  //
  // The field exists exactly because of this bug, and its comment in home.h
  // already warned: "it was missing, and that's why the detail page always
  // opened item 0". Zeroing the struct first ensures the next new field starts
  // defined instead of repeating the story.
  memset(&it, 0, sizeof it);
  it.idx_ = i;
  it.rect = all;
  it.art_img = c->backdrop[0] ? c->backdrop : c->poster;
  it.title_text = c->title_text;
  it.genre_name = c->genre_name;
  it.meta = c->meta;
  openTitle(&it);
}

// Builds the id the addons expect. For a series it's "tt1234567:season:episode";
// without both numbers the answer comes back EMPTY with HTTP 200, and that's why
// addons_fetch hardcoded ":1:1" — which made the whole series show episode 1's
// sources, whichever was chosen.
static void idOfTarget(const CatItem *ci, char *dst, size_t n) {
  int t = 0, e = 0;
  const char *id;
  if (!ci) { if (n) dst[0] = 0; return; }
  id = cat_id_source(ci);
  if (!strcmp(ci->kind, "series")) {
    if (!detail_ep_focus(&t, &e) || t < 1 || e < 1) {
      t = ci->seasonSource > 0 ? ci->seasonSource :
          ci->season > 0 ? ci->season : 1;
      e = ci->episode2 > 0 ? ci->episode2 : 1;
    }
    if (ci->imdbSource[0] && t == 1) {
      int arc = series_alias_monster_season(ci->title_text);
      if (arc > 0) t = arc;
    }
    snprintf(dst, n, "%s:%d:%d", id, t, e);
  }
  else
    snprintf(dst, n, "%s", id);
}

// The Diagnostics screen was opened from the 1.4.2 card, not from Settings.
static int diagDaHome;

// SCREEN CROSSFADE (Netflix-style). Switching between the top-level screens
// (Home, Search, Explore, Library, Schedule, Settings...) used to be a hard
// cut, and the new screen then filled in over several frames: text is
// rasterized at most TXT_BY_FRAME lines per frame (text.c), so the Search
// keyboard visibly built itself row by row. Now the old screen is captured once
// into the snapshot FBO and fades out over the new one in NV_SWAP_MS, which
// also hides that trickle. Cost: one extra render of the old screen on the
// first frame, then one full-screen textured quad while the fade runs.
// swapPhase: 0 = idle, 1 = capture the old screen on the next draw, 2 = fading.
#define NV_SWAP_MS 260.0f
static Screen_ swapOf;
static int swapPhase;
static Uint32 swapEm;
static float swapT;
static int swapHeld, swapWaited;       // the fade waits for the new screen's text
static unsigned long swapRefused;

// The same fade for pages that open OVER the screen (title page to title page,
// "See all"): see app_snap_screen in app.h.
static int overOn, overSkip, overBlack;
static int overSheet;     // the photograph is of the Sources sheet, and goes over it
static int overKeep;      // the photograph of what comes next is already taken
static int overHold;
static GfxRect overArea;           // w 0: the whole screen
static int overWaits, overWaited;     // see app_snap_wait
static unsigned long overRefused;
static Uint32 overEm;
static float overT;
static int overDrawn;                // the photograph has been on screen at least once

static int   swapWaits;              // see app_snap_wait
static float swapWas;                // what was left of the fade a new swap cut short
static void leaveTitle(void);
static void swapScreen(Screen_ new2) {
  if (new2 == screen) return;
  if (new2 == SCREEN_LIVE) {          // one picture at a time
    if (player_mini_film()) leaveTitle(); else if (player_mini_active()) player_close_mini();
  } else if (screen == SCREEN_LIVE) live_tv_leave();
  field_dismiss();   // the TV's keyboard does not outlive the page that called it
  phone_card_dismiss();
  live_add_dismiss();
  truehd_card_dismiss();
  dolby_card_dismiss();
  nord_card_dismiss();
  trusted_card_dismiss();
  // Only between screens that actually draw something under the bar: login
  // and profile pick have their own entrances.
  swapWas = swapPhase == 2 ? anim_smooth(1.0f - swapT) : 0.0f;
  swapPhase = 0; overOn = 0;
  if (!anim_policy_reduced && gfx_snap_ok() &&
      screen != SCREEN_LOGIN && screen != SCREEN_CHOICE_PROFILE &&
      new2 != SCREEN_LOGIN && new2 != SCREEN_CHOICE_PROFILE) {
    swapOf = screen;
    swapPhase = 1;
  }
  // The channel goes to the corner: the new page closes over its picture instead.
  if (screen == SCREEN_LIVE && live_tv_corner()) swapPhase = 0;
  screen = new2;
  // Each screen clears its own state when opened: going back to search with the
  // text from two navigations ago would be garbage, not useful memory.
  switch (screen) {
    case SCREEN_EXPLORE:   explore_start();   break;
    case SCREEN_GUIDE:       guide_open();         break;
    case SCREEN_SEARCH:      search_start();      break;
    case SCREEN_DISCOVER: showcase_start(); break;
    case SCREEN_LIBRARY: library_start(); break;
    case SCREEN_SCHEDULE:     schedule_ui_start();   break;
    case SCREEN_FIND:        find_start();        break;
    case SCREEN_YOURS:       yours_start();       break;
    case SCREEN_LIVE:        live_tv_start();     break;
    case SCREEN_PROFILE:     profile_open(); requestProfile(); break;
    case SCREEN_SETTINGS:    settings_start();    break;
    case SCREEN_DIAGNOSTICS: diagnostics_start(); break;
    default: break;
  }
}

static int panelReturn;   // the open title came from the Saved panel

// The episode a Continue watching card / the spotlight's Resume plays: the
// card's own, or the NEXT one when the card's has finished (next_to_item).
// Shared by the play request and the spotlight's source prefetch, so both
// name the same id.
static void episodeDaResumed(int idx_, int *t, int *e) {
  const CatItem *cw = cat_item(idx_);
  NextSuggestion next;
  *t = *e = 0;
  if (!cw || strcmp(cw->kind, "series")) return;
  *t = cw->season; *e = cw->episode2;
  if (cw->imdbSource[0] && *t == 1) {
    int arc = series_alias_monster_season(cw->title_text);
    if (arc > 0) *t = arc;
  }
  if (next_to_item(cw, cat_episode(idx_, 0), cat_n_episodes(idx_),
                     (long long)time(NULL) * 1000LL, &next)) {
    *t = next.season; *e = next.episode2;
  }
}

static void targetPlayer(char *target, size_t size) {
  const CatItem *c = cat_item(player_index());
  const char *id;
  int t, e;
  player_episode_current(&t, &e);
  // Channel on air: the id frozen at opening wins over the index, which a
  // catalog republish may already have pointed at another item.
  if (player_id_channel()[0]) { snprintf(target,size,"%s",player_id_channel()); return; }
  if (!c) { target[0] = 0; return; }
  id = cat_id_source(c);
  if (t > 0 && e > 0) snprintf(target,size,"%s:%d:%d",id,t,e);
  else snprintf(target,size,"%s",id);
}
static void fetchToPlayer(void) {
  char target[64]; targetPlayer(target,sizeof target);
  const char *idC = player_id_channel();
  // A new episode starts a new source cycle. The previous episode's automatic
  // source must not contaminate the watchdog or the exclusion list.
  clearSourceVOD();
  // STAMPS THE TARGET BEFORE ASKING (issue #101). The list that comes back
  // knows which episode it belongs to; without this nobody can tell "the E6
  // list" from "the E5 list nobody invalidated". See streams.h.
  stream_set_target(target);
  if (idC[0]) { addons_fetch(target,"tv"); addons_fetch_subtitles(target,"tv"); return; }
  {
    const CatItem *c = cat_item(player_index());
    if (c && target[0]) {
      addons_fetch(target,c->kind);
      addons_fetch_subtitles(target,c->kind);
    }
  }
}
// BASE ID OF THE TITLE IN PLAY, without ":season:episode".
//
// It's the source preference key, and it's PER TITLE on purpose: issue #56 asks
// for the next episode to stay on the previous one's source, so a per-episode
// record would be useless — it would only exist after the person had already
// chosen in that episode.
//
// Live channels have no preference: their list differs on every zap, the
// "provider" is the same for all the addon's channels, and there the
// dead-source watchdog is in charge. Returns empty, and empty turns all this
// off.
static void idBaseOfTitle(char *dst, size_t size) {
  const CatItem *c;
  if (size) dst[0] = 0;
  if (player_id_channel()[0]) return;
  c = cat_item(player_is_open() ? player_index() : detail_index());
  if (!c || !c->imdb[0]) return;
  source_pref_id_base(cat_id_source(c), dst, (unsigned)size);
}

static void openSourcesOfTitle(void) {
  int idx=player_is_open()?player_index():detail_index();
  const CatItem *item=cat_item(idx);
  int t=0,e=0;
  char line[240]="";
  stream_sheet_identity(item);
  if(player_is_open()) {
    stream_sheet_context(player_line_episode());
  } else if(item && !strcmp(item->kind,"series") && detail_ep_focus(&t,&e) && t>0 && e>0) {
    snprintf(line,sizeof line,settings_lang_english()?"S%dE%d":"T%dE%d",t,e);
    for(int i=0;i<cat_n_episodes(idx);i++) {
      const CatEp *ep=cat_episode(idx,i);
      if(ep && ep->season==t && ep->episode2==e && ep->name_str[0]) {
        snprintf(line,sizeof line,settings_lang_english()?"S%dE%d · %s":"T%dE%d · %s",t,e,ep->name_str);
        break;
      }
    }
    stream_sheet_context(line);
  } else stream_sheet_context("");
  if (!player_is_open()) stream_sheet_from(detail_sources_rect());
  stream_sheet_open();
}

// THE END OF A FILM OR AN EPISODE: from the player, or from the corner when it is
// closed there. Saves the position and, when the title was not in Continue
// Watching yet, asks for the row to be made again.
static void leaveTitle(void) {
  int idx = player_index();
  const CatItem *ci = idx >= 0 ? cat_item(idx) : NULL;
  int inRow = 0;
  if (ci && ci->imdb[0]) {
    int r;
    for (r = 0; r < cat_n_rows() && !inRow; r++) {
      const CatRow *f = cat_row(r);
      if (!f || strcmp(f->key2, "continue_watching")) continue;
      { int k;
        for (k = 0; k < f->n; k++) {
          const CatItem *it = cat_item(f->ini + k);
          if (it && !strcmp(it->imdb, ci->imdb)) { inRow = 1; break; }
        } }
    }
    if (!inRow) {
      printf("[home] %s wasn't in Continue watching: redoing\n",
             ci->imdb);
      fflush(stdout);
      desc_repeat();
    }
  }
  player_end();
}
// THE CORNER AND THE FULL SCREEN (2.0). The sources in memory may be of a title
// opened meanwhile: the ones of what is playing are asked for again, so that the
// player's Sources panel does not list another film.
static void cornerBack(void) {
  char target[64];
  const CatItem *c;
  if (!player_mini_film()) { player_restore(); return; }
  if (menu_is_open()) menu_close();
  player_restore();
  targetPlayer(target, sizeof target);
  c = cat_item(player_index());
  if (c && target[0] && !stream_list_of_target(target)) {
    stream_set_target(target);
    addons_fetch(target, c->kind);
  }
}
// A catalog that is replaced starts without the cast and episodes that opening a title
// had fetched, and the player shows both: they are asked for again (from the disk).
static void playerDetails(void) {
  static unsigned known;
  const CatItem *c;
  int i;
  if (!player_is_open() || player_id_channel()[0]) return;
  if (known != cat_revision()) {
    known = cat_revision(); i = player_index(); c = cat_item(i);
    if (c && !desc_episodes_loading(i) && (strcmp(c->kind, "series") ? c->nCast == 0 : cat_n_episodes(i) < 1))
      desc_episodes(i, series_alias_monster_card_season(c) ? 1 : c->seasonSource);
  }
  desc_episodes_pending();
}
// One media element on the TV: an automatic trailer stays shut while a film is in
// the corner, and one the person asked for closes the corner first.
static int trailerGuard(int wanted) {
  if (live_tv_has() || live_tv_corner()) {
    if (!wanted) return 1;
    live_tv_let_go();
    return 0;
  }
  if (!player_mini_film()) return 0;
  if (!wanted) return 1;
  leaveTitle();
  return 0;
}
static int homeTopFree(void) {      // nothing over Home, and it is at its top: Back is the corner's
  return screen == SCREEN_HOME && !detail_is_open() && !spanel_is_open() && !menu_is_open() && !ctx_is_open() &&
         !see_all_is_open() && !notices_is_open() && home_at_top();
}
// Something that has the screen for itself: the corner shuts its picture meanwhile.
static int cornerCovered(void) {
  return stream_sheet_is_open() || tracks_is_open() || spanel_is_open() || notices_is_open() ||
         episodes_is_open() || art_swap_is_open() || update_is_open() ||
         (screen == SCREEN_SETTINGS && settings_modal_is_open()) ||
         (screen == SCREEN_ADDONS && addons_ui_modal_is_open());
}
static void cornerStep(void) {
  int film = player_mini_film();
  // Live TV takes the picture: a film in the corner ends there, its place is kept.
  if (film && screen == SCREEN_LIVE && !detail_is_open()) { leaveTitle(); film = 0; }
  if (live_tv_has() || live_tv_corner()) {
    // A film opens, or there is nobody to watch it.
    if (player_is_open() || player_mini_active() || screen == SCREEN_GUIDE || screen == SCREEN_LOGIN || screen == SCREEN_CHOICE_PROFILE) live_tv_let_go();
    else if (live_tv_corner()) {
      menu_set_corner(1);
      live_tv_corner_cover(cornerCovered(), menu_on_corner(),
                           settings_one_row() && !see_all_is_open() && (detail_is_open() || screen == SCREEN_HOME || screen == SCREEN_YOURS));
      if (menu_asked_corner()) live_tv_back();
      return;
    }
  }
  if (film && (player_mini_ended() || player_mini_faded() || screen == SCREEN_GUIDE || screen == SCREEN_LOGIN ||
               screen == SCREEN_CHOICE_PROFILE)) { leaveTitle(); film = 0; }
  menu_set_corner(film);
  if (menu_asked_corner() && film) { cornerBack(); return; }
  player_mini_place(settings_one_row() && !see_all_is_open() &&
                    (detail_is_open() || screen == SCREEN_HOME || screen == SCREEN_YOURS));
  if (!film) return;
  player_mini_focus(menu_on_corner());
  player_mini_cover(cornerCovered());
}

static void episodeOfDetail(void) {
  int t=0,e=0;
  detail_ep_focus(&t,&e);
  player_set_episode(t,e);
}

// Stalker portal channel: the source does NOT come from an addon, and the link
// is single-use.
//
// Each playback asks for a new `create_link`. Storing the URL would be the one
// mistake this path doesn't forgive: it's valid for minutes, and what survives
// pause, zap and app reopen is the `cmd`, which lives in stalker.c.
//
// Blocks ~200-600 ms on the TV, on the drawing thread. It's the same cost the
// addon branch next to it already pays: stream_channel_first_live creates
// threads and JOINS them here, spending up to half a second per dead source.
// One request is less than that, and the channel doesn't open without it
// anyway.
static int buildChannelStalker(const char *id, const char *url) {
  Stream s;
  if (!id || !id[0] || !url || !url[0]) return -1;
  memset(&s, 0, sizeof s);
  snprintf(s.url, sizeof s.url, "%s", url);
  snprintf(s.label2, sizeof s.label2, "%s", "IPTV portal");
  snprintf(s.provider, sizeof s.provider, "%s", "stalker");
  s.fileIdx = -1;
  stream_set_list(&s, 1);
  return 0;
}

// Xtream channel: the URL is stable and comes from the registration (see
// xtream.h). Doesn't go to the network; it's the same single-source list format
// as the Stalker portal.
static int resolveChannelXtream(void) {
  Stream s;
  char url[4096];
  if (!xtream_url(player_id_channel(), url, sizeof url)) return -1;
  memset(&s, 0, sizeof s);
  snprintf(s.url, sizeof s.url, "%s", url);
  snprintf(s.label2, sizeof s.label2, "%s", "Xtream");
  snprintf(s.provider, sizeof s.provider, "%s", "xtream");
  s.fileIdx = -1;
  stream_set_list(&s, 1);
  return 0;
}

// Only one worker may exist. The drawing thread only joins after DONE; while
// RUNNING, a switch invalidates by generation and schedules the next request.
// That way Xtream (synchronous) doesn't wait for Stalker and an addon doesn't
// reuse the handle.
static void processSourceJob(void) {
  SourceJob *job = &sourceJob;
  int kind, renewing, result, state, sameId = 1;
  Uint32 deadline;
  unsigned gen;
  char id[80], url[4096];
  int apply;
  if (!threadSourceLive ||
      atomic_load_explicit(&job->state, memory_order_acquire) != FJOB_DONE)
    return;
  pthread_join(threadSource, NULL);
  threadSourceLive = 0;
  state = atomic_load_explicit(&job->state, memory_order_relaxed);
  (void)state;
  kind = job->kind; renewing = job->renewing; result = job->result;
  deadline = job->deadline; gen = job->gen;
  snprintf(id, sizeof id, "%s", job->id);
  snprintf(url, sizeof url, "%s", job->url);
  atomic_store_explicit(&job->state, FJOB_IDLE, memory_order_release);
  apply = gen == sourceRequestGen &&
            gen == atomic_load_explicit(&stalkerGen, memory_order_acquire);
  if (kind == FJOB_STALKER) {
    const char *idCurrent = player_id_channel();
    sameId = idCurrent[0] && !strcmp(id, idCurrent);
    if (renewing) {
      int session = (player_is_open() || player_mini_active()) && !player_wants_quit();
      if (apply && sameId && session && result == 0 && url[0] &&
          buildChannelStalker(id, url) == 0) {
        const Stream *s = stream_item(0);
        stalkerRenewing = 0;
        stalkerAttempts++;
        stream_set_current(0);
        channelSourceIdx = 0;
        channelSourceSince = SDL_GetTicks();
        if (s) player_set_source(s->url);
        milestone("canal: link renovado");
      } else if (apply && sameId) {
        stalkerRenewing = 0;
        channelSourceIdx = -1;
        if (session) {
          if (player_mini_active()) player_close_mini();
          else player_error_source();
        }
      }
      apply = 0; // renewal was already applied here, never in the generic block
    } else if (apply && sameId &&
               (player_is_open() || player_mini_active()) && !player_wants_quit() &&
               result == 0 && url[0] &&
               buildChannelStalker(id, url) == 0) {
      sourceChosen = 0;
      channelSourceDeadline = CHANNEL_SOURCE_DEADLINE_MS;
    } else if (apply) {
      sourceChosen = -1;
    }
  } else if (apply) {
    sourceChosen = result;
    if (kind == FJOB_CHANNEL) channelSourceDeadline = deadline;
  }
  // The old job was collected. Only now can the slot take the request left
  // pending during the switch; a new generation makes the pending one obsolete.
  if (sourcePendingKind &&
      (sourcePendingRenewing || waitingSource == 2) &&
      sourcePendingGen == sourceRequestGen &&
      sourcePendingGen == atomic_load_explicit(&stalkerGen, memory_order_acquire)) {
    int pKind = sourcePendingKind, pRenewing = sourcePendingRenewing;
    unsigned pGen = sourcePendingGen;
    char pId[80];
    snprintf(pId, sizeof pId, "%s", sourcePendingId);
    clearSourcePending();
    if (startSourceJob(pKind, pGen, pId, pRenewing) < 0) {
      if (pRenewing) stalkerRenewing = 0;
      else sourceChosen = -1;
    }
  }
}
static void cancelSourceIfLeft(void) {
  int jobStalker = (threadSourceLive && sourceJob.kind == FJOB_STALKER) ||
                   sourcePendingKind == FJOB_STALKER;
  if (jobStalker &&
      (player_wants_quit() || (!player_is_open() && !player_mini_active()))) {
    newGenSource();
    stalkerRenewing = 0;
    sourceChosen = -1;
    channelSourceIdx = -1;
    clearSourcePending();
  }
  // THE SAME FOR A MOVIE OR AN EPISODE. The check of its sources went on for up to
  // 10 s each after Back, and until it ended Play on the title page did nothing:
  // no player, no word on the screen.
  if (waitingSource && !player_id_channel()[0] && !player_mini_active() &&
      (player_wants_quit() || !player_is_open())) {
    newGenSource();
    waitingSource = 0;
    sourceChosen = -2;
    clearSourcePending();
    stream_check_stop(1);
  }
}

// NO SOURCE, WITH THE CAUSE ON THE CARD (issue #112). Before, this always gave
// the generic card: "Couldn't open the source / Open Sources to choose another
// option" — on a channel whose list came back empty, nothing was opened and the
// Sources sheet would be empty, so both sentences sent the person to a dead
// end. In log 1647 (Samsung) there were eight channels like that and the report
// was "black screen". The cause already existed for the sources sheet
// (addons_reason_empty); here it becomes the card title. With no known cause
// (list from cache, or there were sources and none worked) the channel still
// gets a channel sentence, and movies get the generic one.
static void errorNoSource(void) {
  char reason[160];
  int channel = player_id_channel()[0] != 0;
  int noPlan = debrid_no_plan();
  // DEBRID ACCOUNT WITHOUT A PLAN comes first: it's the cause the person can
  // fix, and "no source works" alone sent them looking for another source from
  // the same service (logs 1731-1774). The notice is marked as given.
  if (noPlan && !channel) {
    (void)debrid_no_plan_new();
    player_error_source_reason(i18n(debrid_no_plan_phrase(noPlan)),
        i18n("Open Sources to pick a direct source."));
  } else if (!channel && debrid_outside_of_cache() > 0) {
    // NONE WORKED AND THERE WERE UNCACHED TORRENTS (TorBox's "P2P"). Autoplay
    // doesn't order downloads — it only plays what's ready —, but the sheet
    // does. Without this sentence the person read "no source" on a full list.
    player_error_source_reason(i18n("The torrent sources in this list aren't cached on your debrid service"),
        i18n("Open Sources and pick one: the service starts downloading it."));
  } else if (!channel && stream_reason_hidden(reason, sizeof reason))
    player_error_source_reason(reason,
        i18n("To see them anyway, turn off \"Hide bad sources\" in Settings, Playback."));
  else if (!channel && stream_last_notice()) {
    // Every one that was tried led to the debrid service's notice.
    const char *what, *hint;
    source_notice_words(stream_last_notice(), &what, &hint);
    player_error_source_reason(i18n(what), i18n(hint));
  } else if (addons_reason_empty(reason, sizeof reason))
    player_error_source_reason(reason, channel
        ? i18n("Pick another channel in the guide or try again later.")
        : i18n("Open Sources to pick another option or reload."));
  else if (channel)
    player_error_source_reason(i18n("No source for this channel opened right now"),
        i18n("Pick another channel in the guide or try again later."));
  else player_error_source();
}

// HAND-PICKED TORRENT WITHOUT A URL — TorBox's "P2P".
//
// The sheet handed the choice to player_set_source(s->url), and on a torrent
// that only has an infoHash the url is EMPTY: player_set_source returns
// silently and the player stays on "loading" forever. Logs 1739 (1.4.1) and
// 2325 (1.4.3): "source chosen: Torrentio 1080p" and no "[video] URL" after.
// Only autoplay went through debrid — and autoplay, on purpose, only plays
// what's cached. An uncached torrent on TorBox therefore played by no path at
// all.
//
// Here the choice goes to debrid_resolve_chosen ON ITS OWN THREAD (debrid's
// network takes seconds, and the TV can't stop drawing), which tells the
// service to download what it doesn't have. Done: play. Still downloading: the
// card says who's downloading and how much is left, instead of a frozen screen.
//
// ONE THREAD AT A TIME, like the source one. A new choice while one is running
// stays PENDING and goes when the previous one finishes; `torrentSession` bumps
// on every choice, and an answer arriving for an old choice is discarded.
typedef struct {
  _Atomic int state;           // 0 livre, 1 rodando, 2 pronto
  int idx_, result, pct;
  unsigned genList, session;
  int notice;                  // NOTICE_*: where the link leads, when not to a video
  int ask;                     // 1 = look at that at all (a channel's link isn't asked for)
  volatile int stop, waiting;  // the choice is no longer wanted; the link is asked for again
  char url[4096], service[32];
} TorrentJob;
static TorrentJob torrentJob;
static pthread_t threadTorrent;
static int threadTorrentLive;
static unsigned torrentSession;
static int torrentPending = -1;
static unsigned torrentPendingGen;

static void *resolveTorrentChosen(void *u) {
  TorrentJob *j = u;
  j->result = stream_resolve_chosen(j->idx_, j->genList, j->url,
                                           sizeof j->url, j->service,
                                           sizeof j->service, &j->pct);
  if (j->result == 1 && j->ask)
    j->notice = stream_ask_chosen(j->idx_, j->genList, j->url, sizeof j->url, &j->stop, &j->waiting);
  atomic_store_explicit(&j->state, 2, memory_order_release);
  return NULL;
}
static int startTorrentJob(int idx_, unsigned genList) {
  TorrentJob *j = &torrentJob;
  if (threadTorrentLive) {
    j->stop = 1;
    torrentPending = idx_;
    torrentPendingGen = genList;
    return 1;
  }
  j->idx_ = idx_; j->genList = genList; j->session = torrentSession;
  j->result = 0; j->pct = -1; j->url[0] = 0; j->service[0] = 0;
  j->notice = NOTICE_NONE; j->ask = !player_id_channel()[0]; j->stop = j->waiting = 0;
  atomic_store_explicit(&j->state, 1, memory_order_release);
  if (pthread_create(&threadTorrent, NULL, resolveTorrentChosen, j) != 0) {
    atomic_store_explicit(&j->state, 0, memory_order_release);
    return -1;
  }
  threadTorrentLive = 1;
  return 0;
}
// Manual choice of a torrent: opens the player on "loading" (the caller already
// opened it) and asks debrid for the url. Of a link: asks where it leads, before the player
// and the subtitle search do so at the same time (askLink in streams.c).
static void requestTorrentChosen(int idx_) {
  const Stream *s = stream_item(idx_);
  torrentSession++;
  torrentPending = -1;
  if (startTorrentJob(idx_, stream_list_gen()) < 0) {
    player_error_source();
    return;
  }
  if (s && !s->url[0]) player_toast(i18n("Asking the debrid service for the torrent…"), 5000);
}
// The card for a source that led to an add-on's notice. It goes behind the others for a while.
static void cardOfNotice(int current, int notice) {
  const char *what, *hint;
  if (current >= 0) { stream_mark_trouble(current, notice); stream_auto_delete(current); }
  source_notice_words(notice, &what, &hint);
  player_error_source_reason(i18n(what), i18n(hint));
  sourceNoticeCard = 1;
}
static void processTorrentJob(void) {
  TorrentJob *j = &torrentJob;
  int valid;
  if (!threadTorrentLive) return;
  if (atomic_load_explicit(&j->state, memory_order_acquire) != 2) {
    if (j->session != torrentSession || !player_is_open() || player_wants_quit()) j->stop = 1;
    else if (j->waiting == 1) {
      j->waiting = 2;
      player_wait_note(i18n("Your debrid service is getting it ready"));
    }
    return;
  }
  pthread_join(threadTorrent, NULL);
  threadTorrentLive = 0;
  atomic_store_explicit(&j->state, 0, memory_order_release);
  // The answer only counts for the SAME choice, on the same list, with the
  // player still waiting for it: a new episode, another source chosen or the
  // player closed in between make the old answer play nothing.
  valid = j->session == torrentSession && player_is_open() && !player_wants_quit() &&
           stream_current() == j->idx_ && stream_list_gen() == j->genList;
  if (valid) {
    if (j->result == 1 && j->notice) cardOfNotice(j->idx_, j->notice);
    else if (j->result == 1 && j->url[0]) {
      const Stream *s = stream_item(j->idx_);
      player_set_source(j->url);
      // A SOURCE THE ADDON MARKS AS UNCACHED ("⏳", "[TB download]"):
      // playing the link is what tells the service to download, and what the
      // addon returns while downloading is a ~8 s notice clip (logs 1136,
      // 2191,
      // 2501). The clip closes the player with nothing on screen; the notice
      // says what's happening and what to do.
      if (s && s->outsideCache)
        player_toast(i18n("Source not cached: the debrid service starts downloading it. If a short notice plays, try again in a few minutes."), 9000);
    } else if (j->result == DEBRID_DOWNLOADING) {
      char title_text[160];
      const char *serv = j->service[0] ? j->service : "debrid";
      if (j->pct >= 0)
        snprintf(title_text, sizeof title_text, i18n("%s is downloading this torrent (%d%%)"),
                 serv, j->pct);
      else
        snprintf(title_text, sizeof title_text, i18n("%s is downloading this torrent"), serv);
      player_error_source_reason(title_text,
          i18n("It stays in your account: pick this source again in a few minutes."));
    } else if (j->result == 0 && debrid_no_plan()) {
      player_error_source_reason(i18n(debrid_no_plan_phrase(debrid_no_plan())),
          i18n("Open Sources to pick a direct source."));
    } else if (j->result == 0) {
      player_error_source_reason(i18n("The debrid service couldn't open this torrent"),
          i18n("Open Sources to pick another option."));
    } else {
      player_error_source();
    }
  }
  if (torrentPending >= 0) {
    int i = torrentPending;
    torrentPending = -1;
    if (startTorrentJob(i, torrentPendingGen) < 0 && player_is_open())
      player_error_source();
  }
}

// Movies/series have no channel watchdog because there's no station switching.
// Still, the URL probe doesn't prove the decoder will accept the file:
// some links answer HTTP 200 and uMS stays in load with no error. If autoplay
// fell into that case, drop the candidate from the queue and check the next; a
// manual choice stays intact.
// Asks for the next automatic candidate to be checked, with the player session
// open. 0 when it couldn't even ask (already showed the error).
static int requestNextSourceVOD(void) {
  unsigned gen = newGenSource();
  waitingSource = 2;
  sourceRequestGen = gen;
  sourceChosen = -2;
  clearSourcePending();
  if (requestSourceJob(FJOB_ADDON, gen, NULL, 0) < 0) {
    waitingSource = 0;
    clearSourceVOD();
    player_error_source();
    return 0;
  }
  return 1;
}
// THE FILE IS NOT THE TITLE: it opened and lasts a couple of minutes. A fake is remembered,
// so it is not offered for this title again. A notice of the debrid service (source_notice.h)
// only puts the source behind the others for a while. Chosen by the app, the next one follows
// by itself; picked by hand, the card says what it was and the person decides.
static void refuseWrongLength(void) {
  static const char *NOTICE[] = { "", ", a notice: couldn't open", ", a notice: still downloading", ", a notice: gone", ", a notice: account", ", a notice" };
  int forGood, current, notice = NOTICE_NONE;
  double sec;
  const Stream *s;
  char target[64], text[160];
  if (waitingSource != 0 || !player_is_open() || player_wants_quit() || player_is_away()) return;
  if (!player_wrong_length(&sec, &forGood, &notice)) {
    if (player_length_right()) stream_mark_trouble(stream_current(), NOTICE_NONE);
    return;
  }
  if (!forGood && !notice) notice = NOTICE_OTHER;
  current = stream_current();
  s = stream_item(current);
  targetPlayer(target, sizeof target);
  printf("[source] %d is not the title: %.0f s long%s\n", current, sec, forGood ? ", a fake" : NOTICE[notice]);
  fflush(stdout);
  milestone("source: far too short for the title");
  if (s && forGood) { fake_sources_add(target, s); stream_remove(current); }
  else if (current >= 0) { stream_mark_trouble(current, notice); stream_auto_delete(current); }
  if (sourceVODAuto && sourceVODFakes < VOD_FAKES_MAX && stream_auto() >= 0) {
    // It opened and was told apart at once: that is not one of the failed attempts.
    if (sourceVODAttempts > 0) sourceVODAttempts--;
    sourceVODFakes++;
    if (forGood) snprintf(text, sizeof text, i18n("Skipped a fake, only %d minutes long"), (int)(sec / 60.0 + 0.5));
    else snprintf(text, sizeof text, "%s", i18n(source_notice_skipped(notice)));
    player_drop_source(text);
    (void)requestNextSourceVOD();
    return;
  }
  sourceVODAuto = 0;
  player_drop_source(NULL);
  if (forGood) {
    snprintf(text, sizeof text, i18n("This source is a fake, only %d minutes long"), (int)(sec / 60.0 + 0.5));
    player_error_source_reason(text, i18n("It won't be offered for this title again. Another source may be the real one."));
  } else cardOfNotice(current, notice);
}
// None of the others will do: back to the first one refused, which was the best but for its
// language. It is not refused again.
static int returnToDub(void) {
  if (sourceVODDub < 0 || sourceVODDubGen != stream_list_gen()) return 0;
  printf("[source] nothing better: back to %d\n", sourceVODDub);
  stream_auto_restore(sourceVODDub);
  sourceVODDub = -1; sourceVODDubs = VOD_DUBS_MAX; sourceVODAttempts = 0;
  return 1;
}
// THE FILE HAS NO AUDIO IN THE WANTED LANGUAGE, whatever its name promised ("Dubbed", or a
// flag that was only about the subtitles). Chosen by the app, the next one that can have it
// follows; picked by hand, or with no other to go to, it plays and a line says so.
static void refuseWrongAudio(void) {
  const char *lang;
  int current, another, back = 0;
  char text[160];
  if (waitingSource != 0 || !player_is_open() || player_wants_quit() || player_is_away() ||
      player_id_channel()[0] || !(lang = tracks_audio_missing(SDL_GetTicks()))) return;
  current = stream_current();
  printf("[source] %d has no audio in '%s'\n", current, lang);
  fflush(stdout);
  // Only at the start: a minute into the film a new source is worse than a line.
  another = sourceVODAuto && current >= 0 && current != stream_preferred() && SDL_GetTicks() - sourceVODSince < 60000u;
  if (another && (sourceVODDubs >= VOD_DUBS_MAX || !stream_auto_speaks(current))) another = back = returnToDub();
  if (another) {
    milestone("source: no audio in the wanted language");
    if (!back) {
      if (sourceVODDub < 0) { sourceVODDub = current; sourceVODDubGen = stream_list_gen(); }
      sourceVODDubs++;
      if (sourceVODAttempts > 0) sourceVODAttempts--;   // it opened: not a failed attempt
    }
    stream_auto_delete(current);
    snprintf(text, sizeof text, i18n("Skipped a source without %s audio"), i18n(lang_name(lang)));
    player_drop_source(text);
    (void)requestNextSourceVOD();
    return;
  }
  snprintf(text, sizeof text, i18n("This source has no %s audio"), i18n(lang_name(lang)));
  player_toast(text, 5000);
}
// The one that plays is taken out and the next one follows by itself, at the same place in
// the film. 0 = there is no other that would do better: it stays.
static int leaveSource(int current, const char *text) {
  if (current < 0 || VOD_SOURCE_MAX_ATTEMPTS < 2) return 0;
  stream_auto_delete(current);
  if (!stream_auto_fine()) { stream_auto_restore(current); return 0; }
  if (sourceVODAttempts > 0) sourceVODAttempts--;   // it opened: not a failed attempt
  player_drop_source(text);
  return requestNextSourceVOD();
}
// NO SOUND ON THIS TV, whatever was read before it played. Picked by hand, a line says so.
static void refuseSilent(void) {
  int current = stream_current();
  if (waitingSource != 0 || !player_is_open() || player_wants_quit() || player_is_away() || !player_silent()) return;
  milestone("source: no sound this TV can play");
  if (!player_id_channel()[0]) {
    stream_mark_mute(current, SOURCE_MUTE);
    if (sourceVODAuto && leaveSource(current, i18n("Skipped a source without sound for this TV"))) return;
  }
  player_toast(i18n("This TV can't play this source's audio. Switch the source or the audio track."), 6000);
}
// TOO HEAVY FOR THE WAY HERE: it stops to load again and again. The weight is remembered
// (streams.c), so the next film starts with one that plays through. Twice per film at most:
// after that the trouble is somewhere else.
#define VOD_HEAVY_MAX 2
static void refuseHeavy(void) {
  int kbps, said, current;
  char id[24];
  if (waitingSource != 0 || !player_is_open() || player_wants_quit()) return;
  said = player_keeps_up(&kbps);
  if (!said) return;
  current = stream_current();
  printf("[source] %d %s: %d kbps\n", current, said == STALL_SMOOTH ? "plays through" : "keeps stopping to load", kbps);
  fflush(stdout);
  if (said == STALL_SMOOTH) { stream_weight_played(kbps); return; }
  milestone("source: keeps stopping to load");
  stream_weight_stopped(kbps);
  if (sourceVODAuto && sourceVODHeavy < VOD_HEAVY_MAX) {
    int remembered = current == stream_preferred();
    sourceVODHeavy++;
    if (leaveSource(current, i18n("That one kept stopping to load. Opening one that plays through"))) {
      // Picked by hand another day, it would be the first one again the next time.
      if (remembered) { idBaseOfTitle(id, sizeof id); if (id[0]) source_pref_drop(id); stream_prefer(-1); }
      return;
    }
  }
  if (!sourceVODAuto) player_toast(i18n("This source keeps stopping to load. A lighter one from the list will play better"), 7000);
}
static void tryNextSourceVOD(void) {
  static int wasLoading;
  Uint32 since;
  int current, reason = 0, rescued = 0;
  // THE DEADLINE COUNTS FROM THIS LOAD. A film an hour in that loads again (another app had
  // the decoder) was already past the deadline of its first load: thrown out on the spot,
  // and the next source began at 0:00.
  { int loading = player_is_open() && player_loading();
    if (sourceVODSince && (player_is_away() || (loading && !wasLoading))) sourceVODSince = SDL_GetTicks();
    wasLoading = loading; }
  if (player_is_away()) return;
  if (waitingSource == 0 && player_is_open() && !player_wants_quit()) {
    rescued = player_rescue();
    if (rescued > 0) { if (sourceVODSince) sourceVODSince = SDL_GetTicks(); return; }
    if (rescued < 0 && !sourceVODAuto) { player_error_source(); return; }
  }
  if (!sourceVODAuto || player_id_channel()[0] || !player_is_open() ||
      player_wants_quit() || waitingSource != 0 || !sourceVODSince || player_held()) return;
  since = SDL_GetTicks() - sourceVODSince;
  if (rescued < 0 || video_failed() || player_source_failed()) reason = 1;
  else if (player_loading() && since > VOD_SOURCE_DEADLINE_MS) reason = 2;
  else if (video_buffering_ms() > VOD_SOURCE_BUFFER_MS) reason = 3;
  if (!reason) return;

  current = stream_current();
  if (current >= 0) stream_auto_delete(current);
  if (sourceVODAttempts >= VOD_SOURCE_MAX_ATTEMPTS ||
      stream_auto() < 0) {
    if (returnToDub()) { (void)requestNextSourceVOD(); return; }
    printf("[source] auto VOD has no next candidate (reason=%d, %d of %d)\n",
           reason, sourceVODAttempts, VOD_SOURCE_MAX_ATTEMPTS);
    sourceVODAuto = 0;
    player_error_source();
    return;
  }
  if (!requestNextSourceVOD()) return;
  printf("[source] auto VOD discarded %d; checking next (%d/%d)\n",
         current, sourceVODAttempts + 1, VOD_SOURCE_MAX_ATTEMPTS);
  milestone("fonte VOD travou; tentando proxima");
}

// PLAY A CHANNEL, directly — the guide's "OK watches" and the CH+/- zap.
//
// The guide hands over a ready CatItem (full addon id, type "channel"):
// a channel that already went through the catalog gets its index, the rest go
// in via cat_append — the player reads everything from cat_item. Reuses the
// same shutdown
// as the next episode: the old stream stops before the new one asks for a
// source, and waitingSource=1 sends the choice to stream_first_good, like Play
// on the detail page — no sources sheet in between, which for a live channel
// would only get in the way of zapping.
static void playChannel(const CatItem *it) {
  int ni;
  if (!it || !it->imdb[0]) return;
  ni = cat_index_by_imdb(it->imdb);
  if (ni < 0) ni = cat_append(it);
  if (ni < 0) return;
  clearSourceVOD();
  if (player_is_open()) player_end();
  player_open(ni, NULL);
  // cat_append and cat_set_all run together: if a republish crossed both, ni is
  // no longer the channel. The mark guarantees the session.
  player_mark_channel(it);
  newGenSource();        // invalida qualquer resolver do canal anterior
  clearSourcePending();
  channelSourceIdx = -1;             // new channel: the watchdog arms again at the end of the search
  stalkerAttempts = 0;          // canal novo: o teto de renovacao recomeca
  stalkerRenewing = 0;            // resposta de renovacao antiga sera descartada
  // A portal channel isn't in any addon: asking would mean waiting for all
  // their deadlines to get an empty list, with the person watching "loading".
  if (!stalker_e_id(it->imdb) && !xtream_e_id(it->imdb)) {
    // Only the addon that published the channel answers for it; see targetBase
    // in addons.c and what FrostView being down used to cost.
    addons_set_origin(guide_channel_origin());
    addons_fetch(it->imdb, "tv");
    addons_set_origin(NULL);
  }
  waitingSource = 1;
  milestone("guia: buscando fontes do canal");
}

// THE CHANNEL ON AIR GOES TO THE GUIDE, without reloading (25/09/2026). The
// same stream
// only changes rectangle: from full screen (or the corner PiP) to the 800x450
// preview, with the window moving in steps (player_minimize_to_guide). The
// guide focuses the channel's row and stops following focus with the preview —
// only OK on another channel changes what plays. It's the path for: Back on a
// channel opened from the guide, Blue on the mini guide strip, and Guide on the
// bar with the PiP on air.
static void guideWithChannelNoAr(void) {
  char id[80];
  float x, y, w, h;
  snprintf(id, sizeof id, "%s", player_id_channel());
  guide_preview_rect(&x, &y, &w, &h);
  if (player_mini_active()) player_mini_no_guide(x, y, w, h);
  else player_minimize_to_guide(x, y, w, h);
  if (screen != SCREEN_GUIDE || !guide_is_open()) {
    if (screen == SCREEN_GUIDE) guide_open();
    else swapScreen(SCREEN_GUIDE);
  }
  guide_adopt_channel(id);
  printf("[guide] on-air channel went to the preview, no reload\n");
  fflush(stdout);
}

// Did Home load? Without art in the package it doesn't, and until now that
// CRASHED the app: app_start returned 0 and main exited with code 1. In an
// owner's package that never happened because the art went along; in a
// distributable package, which can't carry anyone's art or credentials, that
// was EVERYONE's first run — the app opened and closed, before even the login
// screen.
static int homeReady;

int app_start(const char *dirArt) {
  diagnostics_recover_checkpoint();
  homeReady = home_start(dirArt);
  whatsnew148_dir(dirArt);
  truehd_card_dir(dirArt);
  dolby_card_dir(dirArt);
  if (!homeReady)
    printf("[app] no art in the package: home only shows after the first sync\n");
  menu_start();
  trailer_set_guard(trailerGuard);
  profile_start();
  // BEFORE the first sync and the first discovery: saved_apply_catalog marks
  // `inList` in the cached catalog, so the panel and the Library open correct
  // on the first frame. Reading later would make the local list flicker.
  saved_start();
  // PINNED LISTS, FOR THE SAME REASON AND BEFORE THE FIRST HOME. A Trakt list the
  // Library put on Home only becomes a row when lst_start reinjects its folder in
  // collections.c; calling this only when the Library OPENS, the row would vanish
  // from Home on every restart until the person went there.
  lst_start();
  schedule_start();
  // THE REMEMBERED SOURCE, the same way and for the same reason: it's read
  // before the first Play, which can happen seconds after startup when the
  // person goes straight to "Continue watching".
  source_pref_start();
  // HAND-PICKED ART (#142) too, before the first spotlight: without it read,
  // the hero would open on the automatic picture and switch on the next frame.
  art_pick_start();
  // SAME REASON, ANOTHER LIST: the recommendations cache stores title and
  // poster, so the BLUE panel's Social tab draws on the first frame, before the
  // catalog exists and before the network answers. This opens no connection —
  // recommend_verify does that, further down, with Home already up.
  recommend_start();
  // Without an account the app opens on login. With a stored session it doesn't
  // even go there — asking for the code on every startup would be the same as
  // not storing it.
  if (session_logged_in()) {
    backup_start();
    screen = SCREEN_HOME;
    // With a stored session the cycle starts at startup: it brings the person's
    // addons and Trakt, without which Home shows only what came in the package.
    sync_start();
    // THE PROFILE PICKER OPENS HERE, not a few seconds later.
    //
    // It already showed on accounts with more than one profile, but only when
    // sync
    // answered: Home appeared first and was COVERED afterwards — the worst of
    // both worlds, because the person saw another profile's list for a moment.
    // With the profile cache read in profiles_load_active() the question can be
    // asked on the first frame.
    //
    // This costs NOTHING in measured startup: home_start() above already built
    // Home from the cache ("cached catalog on screen", 844 ms on the TV) before
    // this line, and the update loop keeps feeding Home behind the picker. The
    // screen is a LAYER in front of a ready Home, not a step before it.
    if (profiles_needs_choose()) {
      screen = SCREEN_CHOICE_PROFILE;
      profileBefore = profiles_active();
      profile_picker_start();
    }
  } else {
    screen = SCREEN_LOGIN;
    backup_look();
    login_start();
  }
  return 1;
}

static struct { int on, t, e, point, source; } other;   // see otherEpisodeStep

void app_event(const SDL_Event *e) {
  if (e->type == SDL_QUIT) { quit = 1; return; }
  field_saw(e);
  okkey_event(e);
  // The film is going dark for the episode just picked: a moment without keys, so
  // that nothing else takes the player in the middle of it.
  if (other.on && e->type == SDL_KEYDOWN) return;
  // OK twice in a row on an episode: the second one opened the list again, which
  // forgot the choice.
  if (e->type == SDL_KEYDOWN && (e->key.keysym.sym == SDLK_RETURN || e->key.keysym.sym == SDLK_KP_ENTER) &&
      player_is_open() && episodes_choosing()) return;
  if (crash_event(e)) return;   // crash report of the previous session (crash.c)
  if (nord_down_event(e)) return;

  // The first-run explanation blocks the rest of the UI until acknowledged or
  // closed. It shows on Home but belongs to the Diagnostics flow, so it must
  // come before any global shortcut.
  if (diagnostics_intro_is_open()) {
    diagnostics_intro_event(e);
    return;
  }

  // THE LOG PANEL COMES BEFORE EVERYTHING, including login.
  //
  // It's a diagnostics tool, and the moment it's needed most is exactly when
  // the app is stuck on a screen — the freeze that motivated the Tizen DOM
  // panel happened AT LOGIN. Routed after login, the red key wouldn't reach it
  // and the panel would be useless where it matters most. While open it
  // swallows the whole keyboard, including the KEYUP of the press that opened
  // or closed it (see the trap note in log.c).
  if (log_event(e)) return;
  // THE TV'S KEYBOARD IS UP over Find: letters are letters, not shortcuts.
  if (screen == SCREEN_FIND && field_is_open() && !player_is_open()) {
    if (e->type == SDL_KEYDOWN) leftByUp = e->key.keysym.sym == SDLK_UP;
    find_event(e);
    return;
  }
  // THE NOTICE CENTER comes right after the log panel: with the toast on screen
  if (screen == SCREEN_LIVE && live_add_is_open()) { live_add_event(e); return; }
  // LIVE TV: what the clock offers about a channel, and CH+ and CH-, which change the channel
  // there whatever else they mean elsewhere.
  if (live_tv_note_event(e)) return;
  if (screen == SCREEN_LIVE && e->type == SDL_KEYDOWN &&
      (e->key.keysym.scancode == NV_SCANCODE_CH_UP || e->key.keysym.scancode == NV_SCANCODE_CH_DOWN) &&
      !menu_is_open() && !notices_is_open() && !player_is_open() && !detail_is_open() && !update_is_open()) { live_tv_event(e); return; }
  // BLUE/CH+ open the list, and with the list open it eats the keyboard.
  // Outside those two states it touches nothing (see notices.h).
  if (notices_event(e)) return;
  // THE PROGRAM REMINDER CARD, on any screen: while it's up the side arrows, OK
  // and Back are its own (see guide_reminder.h).
  if (glem_event(e)) return;

  // Login comes before everything, including the player: with no account the
  // rest of the app has no data to work with. The profile picker comes right
  // after, because it defines FOR WHOM the rest of the app will sync.
  if (screen == SCREEN_LOGIN)          { login_event(e);     return; }
  if (screen == SCREEN_CHOICE_PROFILE) { profile_picker_event(e); return; }
  if (enteringProfile) return;

  // TOGGLES THE SAVED PANEL, WITH A COOLDOWN — and the cooldown is the fix.
  //
  // THE BLUE KEY CHANGED OWNER. Up to this version it opened the "Your
  // activity" panel (perfil_abrir_lateral), a summary of minutes watched. Now
  // it opens "Saved". The change was requested like this: the fastest shortcut
  // on the remote should answer "what did I save to watch?", which leads to an
  // action, not "how many minutes did I watch?", which is a report. Whoever
  // pressed BLUE out of habit is told once by the explainer in saved_intro.c.
  //
  // `!e->key.repeat` alone doesn't hold back a HELD key on a TV remote. SDL's
  // `repeat` flag is for the repetition SDL ITSELF generates from a keyboard;
  // the TV firmware sends a held key as a series of SEPARATE KEYDOWNs, each
  // with repeat=0. This block then toggled open/close/open/close several times
  // a second, and what the person sees is the panel with their name "appearing
  // and disappearing too fast to choose anything" — the report in issue #11.
  //
  // 400 ms: above the repeat interval of any remote and well below two
  // deliberate presses. Applies both ways (open and close), because the bug
  // doesn't tell them apart: it's the second event that's extra.
  if(e->type==SDL_KEYDOWN && !e->key.repeat &&
     (e->key.keysym.scancode==NV_SCANCODE_BLUE ||
      (e->key.keysym.sym==SDLK_s && screen==SCREEN_HOME)) &&   // elsewhere it is a letter
     panelHere() && !player_mini_active() && !live_tv_corner()) {
    static Uint32 lastTouch;
    Uint32 nowKey = SDL_GetTicks();
    if (nowKey - lastTouch < 400) return;   // repeticao do firmware
    lastTouch = nowKey;
    if(spanel_is_open())spanel_close();
    // The bell shows a face: the key opens what it is about. With nothing new, Saved.
    else if (island_on() && notices_n_new() > 0) { if (menu_is_open()) menu_close(); notices_open(); }
    else { if (menu_is_open()) menu_close(); spanel_open(); }
    return;
  }

  // THE FIRST-TIME EXPLAINER IS THE TOPMOST of all, after login. It shows only
  // once and asks a question; anything answering underneath would move focus on
  // a screen the person isn't even seeing.
  if (sintro_is_open()) { sintro_event(e); return; }
  // The what's-new card is the other "first time": same reason, same height.
  // THE PiP QUESTION comes BEFORE it: it decides the fate of a video on air —
  // Back here picks "close the video", it doesn't just close a card.
  if (pip_intro_is_open()) { pip_intro_event(e); return; }
  if (whatsnew_is_open()) { whatsnew_event(e); return; }
  // The 1.1 card comes right after, and eats left/right like the Social one:
  // it has seven pages, and letting the key leak would move Home's focus under
  // it. Its OK ADVANCES and only closes on the last page — see whatsnew11.c.
  if (whatsnew11_is_open()) { whatsnew11_event(e); return; }
  if (whatsnew12_is_open()) { whatsnew12_event(e); return; }
  if (whatsnew13_is_open()) { whatsnew13_event(e); return; }
  if (whatsnew131_is_open()) { whatsnew131_event(e); return; }
  if (whatsnew132_is_open()) { whatsnew132_event(e); return; }
  if (whatsnew133_is_open()) { whatsnew133_event(e); return; }
  if (whatsnew134_is_open()) { whatsnew134_event(e); return; }
  if (whatsnew139_is_open()) { whatsnew139_event(e); return; }
  // THE 1.4.2 ONE COMES BEFORE THE 1.4 ONE, and only one of them shows (see
  // whatsnew142.c). "Run diagnostics" opens the screen HERE, in the same event:
  // leaving it for the next frame would give the next card in the queue
  // (telemetry) the chance to open on top of the new screen.
  if (whatsnew142_is_open()) {
    whatsnew142_event(e);
    if (whatsnew142_asked_diagnostics()) {
      diagDaHome = 1;
      swapScreen(SCREEN_DIAGNOSTICS);
      menu_set_dest(MENU_SETTINGS);
    }
    return;
  }
  // The 1.4.8 one opens Settings (in color) or the speed test HERE, in the same
  // event, for the same reason as the 1.4.2 one just above.
  if (whatsnew148_is_open()) {
    whatsnew148_event(e);
    switch (whatsnew148_request()) {
      case N148_ASKED_COLOR:
        settings_open_in_color();
        swapScreen(SCREEN_SETTINGS);
        menu_set_dest(MENU_SETTINGS);
        break;
      case N148_ASKED_SPEED:
        // Same path as the Settings shortcut, but Back returns to Home, where
        // the person came from (diagDaHome), like the 1.4.2 card.
        diagDaHome = 1;
        diagnostics_open_speed();
        swapScreen(SCREEN_DIAGNOSTICS);
        menu_set_dest(MENU_SETTINGS);
        break;
      default: break;
    }
    return;
  }
  if (whatsnew1312_is_open()) { whatsnew1312_event(e); return; }
  if (telemetry_is_open()) { telemetry_event(e); return; }
  // The Social explainer is from the same family, and eats left/right:
  // letting the key leak to Home would move its focus under the card.
  if (rec_intro_is_open()) { rec_intro_event(e); return; }
  if (update_is_open()) { update_event(e); return; }
  if (schedule_notice_is_open()) { schedule_notice_event(e); return; }
  if (recommend_is_open()) { recommend_event(e); return; }
  // THE RECOMMEND MODAL sits above the detail page, the poster menu and the
  // BLUE key panel — the three doors that open it. Below the notice card, which
  // is a question about another recommendation.
  if (rec_send_is_open()) { rec_send_event(e); return; }
  if (!player_is_open() && undo_event(e)) return;

  // The sources sheet sits above everything: it's a question, and while it's up
  // nothing else should answer the D-pad.
  if (!episodes_is_open() && !stream_sheet_is_open() && !guide_overlay_is_open() &&
      tracks_time_event(e)) return;
  if (tracks_is_open()) { tracks_event(e); return; }
  if (episodes_is_open()) { episodes_event(e); return; }
  if (stream_sheet_is_open()) { stream_sheet_event(e); return; }
  // THE GUIDE OVERLAY sits above the player: when open, it gets the D-pad (and
  // the KEYUP of the long OK that marks a favourite — that's why this guard
  // comes before the player and not inside the screens switch).
  if (guide_overlay_is_open()) { guide_event(e); return; }
  // MINI PLAYER (PiP): the channel stays in the corner ALL OVER HOME. Back on
  // any screen only steps back one level and the thumbnail stays on air — only
  // on Home, with nothing on top, does Back have nowhere left to go, and then
  // it belongs to the PiP, closing it for good (YouTube's TV mini-player
  // gesture). BLUE returns full screen without searching sources again; CH+/-
  // zaps without leaving the corner.
  //
  // SCREEN_GUIDE (bucket C / PiP in the guide): Blue and CH+/- land here BEFORE
  // guide_event — restore and zap with the full-screen guide open. Back stays
  // with the guide (leave the guide, PiP continues), as one navigation level.
  if (player_mini_active() && !player_mini_no_guide_active() && e->type == SDL_KEYDOWN) {
    SDL_Keycode mk = e->key.keysym.sym;
    int msc = e->key.keysym.scancode;
    if ((mk == SDLK_AC_BACK || mk == SDLK_ESCAPE || mk == SDLK_BACKSPACE ||
         mk == SDLK_DELETE || msc == NV_SCANCODE_BACK) &&
        screen == SCREEN_HOME && !detail_is_open() && !spanel_is_open() &&
        !menu_is_open() && !ctx_is_open() && !see_all_is_open() &&
        (!player_mini_film() || (home_at_top() && !notices_is_open()))) {
      if (!player_mini_film()) player_close_mini();
      else if (!player_mini_fade_out()) leaveTitle();   // cornerStep ends it
      return;
    }
    if (mk == SDLK_s || msc == NV_SCANCODE_BLUE) { cornerBack(); return; }
    if (player_mini_film() && (mk == SDLK_PAUSE || mk == SDLK_AUDIOPLAY)) { player_mini_toggle(); return; }
    if (!player_mini_film() && (msc == NV_SCANCODE_CH_UP || msc == NV_SCANCODE_CH_DOWN)) {
      const char *id = player_id_channel();
      CatItem it;
      if (id[0] && waitingSource != 2 &&
          guide_zap(id, msc == NV_SCANCODE_CH_UP ? 1 : -1, &it)) {
        player_keep_mini();
        playChannel(&it);
      }
      return;
    }
  }
  // A live channel in the corner: the same keys.
  if (live_tv_corner() && !player_is_open() && e->type == SDL_KEYDOWN) {
    SDL_Keycode mk = e->key.keysym.sym;
    int msc = e->key.keysym.scancode;
    if ((mk == SDLK_AC_BACK || mk == SDLK_ESCAPE || mk == SDLK_BACKSPACE || mk == SDLK_DELETE || msc == NV_SCANCODE_BACK) &&
        homeTopFree()) { live_tv_end(); return; }
    if (msc == NV_SCANCODE_BLUE && !spanel_is_open()) { live_tv_back(); return; }
    if (!spanel_is_open() && live_tv_corner_event(e)) return;
  }
  // The PiP may still follow navigation, but the bar must not capture the D-pad
  // over it. If a channel was minimized while the bar was animating, close the
  // layer before handing the keys back.
  if (player_mini_active() && !player_mini_film() && menu_is_open()) {
    menu_close();
    return;
  }
  // UP at the top edge hands focus to the navigation above the screen.
  if (e->type == SDL_KEYDOWN)
    leftByUp = (e->key.keysym.sym == SDLK_UP);
  if (player_is_open()) { player_event(e); return; }
  if (detail_is_open()) { detail_event(e); return; }
  // THE POSTER MENU OPENED FROM THE PANEL (holding OK on a Saved row)
  // sits on top of it: with both up, the key belongs to the menu.
  if (spanel_is_open()) {
    if (ctx_is_open()) ctx_event(e); else spanel_event(e);
    return;
  }
  if (menu_is_open())   { menu_event(e);   return; }
  // "See all" sits BETWEEN Home and the detail page: it covers Home and the
  // detail page covers it. That's why it comes after detail and before
  // per-screen routing. The poster menu sits ABOVE everything Home shows: it's
  // modal.
  if (ctx_is_open())     { ctx_event(e);     return; }
  if (see_all_is_open()) { see_all_event(e); return; }

  switch (screen) {
    case SCREEN_EXPLORE:   explore_event(e);   break;
    case SCREEN_GUIDE:       guide_event(e);       break;
    case SCREEN_SEARCH:      search_event(e);      break;
    case SCREEN_DISCOVER: showcase_event(e);  break;
    case SCREEN_LIBRARY: library_event(e); break;
    case SCREEN_SCHEDULE:     schedule_ui_event(e);   break;
    case SCREEN_FIND:        find_event(e);       break;
    case SCREEN_YOURS:       yours_event(e);      break;
    case SCREEN_LIVE:        live_tv_event(e);    break;
    case SCREEN_PROFILE:     profile_event(e);     break;
    case SCREEN_SOCIAL:     social_event(e);     break;
    case SCREEN_ADDONS:     addons_ui_event(e);   break;
    case SCREEN_SETTINGS:    settings_event(e);    break;
    case SCREEN_DIAGNOSTICS: diagnostics_event(e); break;
    default:              home_event(e);       break;
  }

  // Up on the spotlight or left on the first card opens the top navigation in
  // the same event; deferring a frame would hand the next arrow to Home.
  if (screen == SCREEN_HOME && home_asked_menu() && sidebar_allowed()) {
    menu_open();
    leftByUp = 0;
  }
}

// The detail page can ask to open ANOTHER title (a credit from an actor's
// filmography, an item in "More like this"). The switch happens here,
// not there: reopening itself in the middle of its own drawing is the kind of
// thing that breaks silently, and the router is already the only place that
// knows how to open a title.
// The eye button: mark as WATCHED. Writes full progress to the app's file and
// tells Trakt, which is the source the owner uses on other devices. It lives in
// the router for the same reason as everything else: it knows the catalog and
// Trakt, and the detail page needn't know either.
extern void cat_history_set_id(const char *imdb, const char *kind, int watched);
static void markWatchedIfRequested(void) {
  const CatItem *c;
  int i;
  if (!detail_asked_watched()) return;
  i = detail_index();
  c = cat_item(i);
  if (!c) return;
  // TOGGLES, and sends to Trakt HISTORY.
  //
  // It was calling trakt_mark (which is /scrobble/pause) with duration 1.0 —
  // and that function starts with `durSec <= 1.0 -> return`. The button only
  // changed the local mirror and Trakt was NEVER told: it looked like it worked
  // and didn't. Now it goes through /sync/history, which is the "I watched"
  // endpoint.
  //
  // And it toggles instead of only marking: the icon already shows both states,
  // so a button that only adds couldn't undo a wrong press.
  // Before: cat_save_progress(i, ..., 1.0). That function's `durSec <= 1.0`
  // guard returned before writing — the local mirror never changed, only Trakt.
  // With no known duration for the item, a whole hour is used as a sentinel:
  // what matters is the percentage (100% or 0%), and that's what sync and the
  // row read. THE STATE IS THE ONE THE EYE SHOWS (cat_item_watched): progress
  // on this TV OR the watched history (Trakt/account, IMDb or TMDB id). It read
  // only the progress, so a movie watched on Trakt long ago showed "watched"
  // nowhere and the press marked it again instead of unmarking.
  //
  // UNMARKING DELETES THE PROGRESS RECORD. It wrote a 0-second record, and
  // prog_write_log_local refuses anything under 1 s: the 100% record stayed,
  // the eye stayed open, and the movie could never be unmarked (Roro,
  // 2026-12-09).
  { int watched = cat_item_watched(c);
    const double dur = 3600.0;
    if (watched) {
      char key2[192];
      prog_key(key2, sizeof key2, c->imdb, 0, 0);
      prog_mark_removed(c->imdb);
      sync_progress_remove(key2);
      trakt_playback_remove(c->imdb);
      cat_reset_progress(i);
    } else {
      cat_save_progress(i, dur, dur);
    }
    cat_item_set_watched(c, !watched);
    episodes_show_marked(i, !watched);
    if (c->imdb[0]) {
      trakt_watched_kind(c->imdb, c->kind, !watched);
      // SIMKL AND THE NUVIO ACCOUNT too (watched.c), each if linked. Trakt goes
      // through the line above; the local history was already written just
      // above, so the eye and the Home mark follow the press at once.
      watched_title(c->imdb, c->kind, c->seasons, c->nSeasons, !watched,
                   watched_dests());
    }
    printf("[app] watched %s: %s\n", watched ? "unmarked" : "marked",
           c->title_text); fflush(stdout); }
}

// A TITLE FETCHED ON DEMAND TAKES SECONDS, and the person may have moved on. It
// used to open wherever they were by then: leaving a page and having another one
// jump in front. Now it opens only if they are still where they asked for it.
// The same wait also had no sign on screen, so OK looked ignored.
static char fetchPlace[80];
static int  fetchLive;
static Uint32 fetchSince, fetchFailed;

static void placeNow(char *dst, size_t n) {
  snprintf(dst, n, "%d|%s|%d|%d", (int)screen, detail_imdb(),
           see_all_is_open(), player_is_open());
}

static void drawFetching(Uint32 now) {
  const char *s;
  float a;
  TxtLine l;
  GfxRect r;
  if (fetchLive && !resolvingId[0] && screen != SCREEN_EXPLORE && now - fetchSince > 250u) {
    s = i18n("Opening…");
    a = anim_smooth((float)(now - fetchSince - 250u) / 180.0f);
  } else if (fetchFailed && now - fetchFailed < 2600u) {
    Uint32 d = now - fetchFailed;
    s = i18n("Couldn't open this title");
    a = d > 2200u ? 1.0f - anim_smooth((float)(d - 2200u) / 400.0f) : 1.0f;
  } else return;
  l = txt_line(TXT_CAPTION2, s, 245, 245, 245, 255);
  r = (GfxRect){ (NV_SCREEN_W - l.w) * 0.5f - 28.0f, NV_SCREEN_H - 132.0f, l.w + 56.0f, l.h + 24.0f };
  gfx_color(r, NV_RADIUS_PILL, 0.06f, 0.06f, 0.07f, 0.88f * a);
  txt_draw_alpha(l, r.x + 28.0f, r.y + 12.0f, a);
}

static void swapOfTitleIfRequested(void) {
  int target = detail_asked_open();
  if (target >= 0) { openByIndex(target); return; }
  // A title that came from OUTSIDE the catalog: discovery fetched the meta on a
  // thread and signals here when it arrived. Opening on the network thread
  // would touch the screen from another thread; this is the only place that
  // opens titles.
  { int live = desc_title_fetching(), new_one = desc_title_ready(), was = fetchLive, here;
    char place[80];
    placeNow(place, sizeof place);
    if (live && !fetchLive) {
      snprintf(fetchPlace, sizeof fetchPlace, "%s", place);
      fetchSince = SDL_GetTicks(); fetchFailed = 0;
    }
    fetchLive = live;
    here = !was || !strcmp(place, fetchPlace);
    if (resolvingId[0]) {
      // The page was already opened with what the result had; this is the same
      // title with its real id, so it takes the page's place.
      if (new_one >= 0) {
        if (strcmp(detail_imdb(), resolvingId) || player_is_open()) new_one = -1;
        else detail_replace_next();
      }
      if (!live || new_one >= 0) resolvingId[0] = 0;
    } else if (new_one >= 0 && !here) {
      printf("[app] title fetched too late, the person moved on\n"); fflush(stdout);
      new_one = -1; queuePlay = 0; panelReturn = 0;
    } else if (new_one < 0 && was && !live && here && screen != SCREEN_EXPLORE) {
      fetchFailed = SDL_GetTicks(); panelReturn = 0;
    }
    // Request from inside the PLAYER: the detail page opened under the video and
    // nobody saw it — "I click and nothing happens". The player closes first.
    if (new_one >= 0) { if (player_is_open()) player_end(); openByIndex(new_one); }
    liveFilmStep(new_one >= 0, live); }
}

// WHAT WAS UNSAVED HERE STAYS UNSAVED (see saved_removed_ms), unless some source
// got it after the removal.
static int accountHas(const char *imdb, long long after) {
  int k;
  for (k = 0; k < account_lib_n(); k++) {
    const AccountLibItem *s = account_lib_item(k);
    if (s->addedMs > after && saved_same_title(s->id, imdb)) return 1;
  }
  return 0;
}
static int unsavedHere(const char *imdb) {
  long long ms = saved_removed_ms(imdb);
  if (!ms || trakt_watchlist_ms(imdb) > ms) return 0;
  // Simkl gives no date. A confirmed removal leaves its list by itself.
  if (simkl_active() && simkl_in_plantowatch(imdb) &&
      (long long)time(NULL) * 1000LL - ms > 600000LL) return 0;
  return !accountHas(imdb, ms);
}

// SAVED IS A FACT ABOUT THE TITLE, AND EVERY COPY OF IT SAYS THE SAME.
//
// A title is in the catalog once per row it is in, plus once for the Trakt
// watchlist, and only that last copy (or the first one, for this TV's list and the
// account's) carried the mark: a saved show opened from any other row said "Not
// saved" (Roro, 2026-12-25). A republish, the cached catalog or a Trakt read that
// started before a removal also bring marks that are no longer true. Whatever
// changed the catalog or the watchlist, this puts all of them right.
typedef struct { char id[64]; } SavedId;   // as long as CatItem.imdb: a channel's id is
static int savedIdCmp(const void *a, const void *b) { return strcmp(((const SavedId *)a)->id, ((const SavedId *)b)->id); }
static void savedMarks(void) {
  static unsigned seen, seenList;
  static SavedId *marked;
  static int cap;
  unsigned list = trakt_watchlist_gen();
  int i, k = 0, n = cat_n();
  char gone[24];
  if (cat_revision_items() == seen && list == seenList) return;
  // Left the Trakt watchlist on another device, and nobody else has it.
  while (trakt_watchlist_gone(gone)) {
    if (saved_has(gone) || accountHas(gone, saved_removed_ms(gone) - 1) || trakt_in_watchlist(gone) > 0 ||
        (simkl_active() && simkl_in_plantowatch(gone))) continue;
    for (i = 0; i < n; i++) {
      const CatItem *c = cat_item(i);
      if (c && c->inList && saved_same_title(c->imdb, gone)) cat_set_in_list(i, 0);
    }
  }
  if (n > cap) {
    SavedId *bigger = realloc(marked, sizeof *marked * (size_t)n);
    if (!bigger) return;
    marked = bigger; cap = n;
  }
  for (i = 0; i < n; i++) {
    const CatItem *c = cat_item(i);
    if (!c || !c->inList || !c->imdb[0]) continue;
    if (unsavedHere(c->imdb)) cat_set_in_list(i, 0);
    else saved_id_title(c->imdb, marked[k++].id, sizeof marked->id);
  }
  if (k > 1) qsort(marked, (size_t)k, sizeof *marked, savedIdCmp);
  for (i = 0; i < n; i++) {
    const CatItem *c = cat_item(i);
    SavedId id;
    if (!c || c->inList || !c->imdb[0]) continue;
    saved_id_title(c->imdb, id.id, sizeof id.id);
    if ((k && bsearch(&id, marked, (size_t)k, sizeof *marked, savedIdCmp)) ||
        (trakt_in_watchlist(id.id) > 0 && !unsavedHere(id.id))) cat_set_in_list(i, 1);
  }
  seen = cat_revision_items(); seenList = list;
}

// ANOTHER EPISODE FROM INSIDE THE PLAYER. The film goes down to black first and
// the cover of the new one comes up from there: the page the play came from is
// not on the screen, and used to show for a moment.
static void otherEpisode(int t, int e, int point) {
  other.on = 1; other.t = t; other.e = e; other.point = point; other.source = 0;
}
// The same for another source from its card (deck.c). The list stays, and the choice goes
// down the path of the Sources sheet; sourceInPlace says that the black is already there.
static int sourceInPlace;
static void otherSource(int i) {
  memset(&other, 0, sizeof other);
  other.on = 1; other.source = i + 1;
}
static void otherEpisodeStep(float dt) {
  int title_text;
  if (!other.on) return;
  if (!player_is_open() || waitingSource == 2) { other.on = 0; return; }
  if (!player_go_dark(dt)) return;
  other.on = 0;
  if (other.source) {
    app_snap_black();
    sourceInPlace = 1;
    stream_sheet_force(other.source - 1);
    other.source = 0;
    return;
  }
  title_text = player_index();
  if (player_went_dark() || !app_snap_of(player_draw)) app_snap_black();
  overKeep = 1;
  player_end();
  player_open(title_text, NULL);
  overKeep = 0;
  player_set_episode(other.t, other.e);
  // AFTER player_set_episode, and the order is the fix for a bug that only
  // exists in the reversed order: definir_episodio resumes the position
  // when the requested episode IS the one the item points to. Pointing
  // first would make the NEW episode inherit the progress of the one that
  // ended — pressing OK at 85% would start the next at 85%.
  //
  // Pointing, though, must happen: it's from ci->temporada/ci->episodio
  // that the next post-playback finds which episode to offer.
  if (other.point) cat_point_episode(title_text, other.t, other.e);
  milestone(other.point ? "next episode: looking for sources" : "another episode: looking for sources");
  fetchToPlayer();
  waitingSource = 1;
}

// "From the start" on live TV: the program is looked up by its title, its page opens, and it
// plays from the beginning with the usual sources.
static void liveFilmStep(int opened, int fetching) {
  static int waits, season, episode, film;      // 1 = its title is being looked up, 2 = its page is on its way
  static Uint32 since;
  char title[200], imdb[24];
  int year, r;
  long tmdb = 0;
  if (live_tv_asked_title(title, sizeof title, &year, &season, &episode, &film)) { live_title_look(title, year, film); waits = 1; }
  if (!waits) return;
  if (screen != SCREEN_LIVE || player_is_open()) { waits = 0; live_title_forget(); return; }
  if (waits == 1 && (r = live_title_found(&tmdb, imdb, sizeof imdb))) {
    waits = r > 0 ? 2 : 0; since = SDL_GetTicks();
    if (tmdb) desc_request_title_tmdb(tmdb, film ? "movie" : "tv");
    else if (r > 0) desc_request_title(imdb);
    else live_tv_tell(i18n("Not found"), i18n("Nobody knows this one by its title"));
    return;
  }
  if (waits == 2 && opened) {
    waits = 0; cwPlayT = season; cwPlayE = episode;
    detail_request_of_start();
  } else if (waits == 2 && !fetching && SDL_GetTicks() - since > 1500u) waits = 0;
}
void app_update(float dt, Uint32 now) {
  // Reduced motion applies to EVERY spring and ramp in the app (anim.h), not
  // just the screens that remembered to ask. One read per frame.
  anim_policy_reduced = settings_animations_reduced();
  // SCREENSAVER: never over playback (player, channel mini player, a
  // full-screen trailer) nor over the login, which has a code to read.
  screensaver_update(dt, now,
                     player_is_open() || player_mini_active() || trailer_full() || live_tv_has() ||
                     screen == SCREEN_LOGIN);
  diagnostics_intro_update(dt, now);
  cancelSourceIfLeft();
  processSourceJob();
  // IMAGE QUALITY REACHES THE TWO MODULES THAT USE IT, and only when it
  // changes. tex_cache and artehero don't include settings.h on purpose: the
  // texture cache and the url policy have no reason to know a Settings screen
  // exists — the router knows both.
  { static int whichApplied = -1;
    int q = settings_quality_image();
    if (q != whichApplied) {
      whichApplied = q;
      tex_quality(q);
      hero_art_quality(q);
    } }
  // The backend must make progress even on login, profiles and transitions that
  // return early: a pending seek on Tizen and the DV fallback deadline on
  // webOS.
  video_pump();
  if (screen == SCREEN_LOGIN) {
    login_update(dt, now);
    // The switch only happens HERE, when the session really exists — not the
    // moment the server answered. That way Home never opens with a half
    // session.
    if (login_done()) {
      // Right after signing in, the first sync cycle: it finds out how many
      // profiles the account has, and without it the picker would have nothing
      // to show.
      sync_reapply_settings();
      if (backup_restore()) setupBack();
      sync_start();
      screen = SCREEN_CHOICE_PROFILE;
      profileBefore = profiles_active();
      profile_picker_start();
      menu_set_dest(MENU_START);
    }
    return;
  }

  // Session lost mid-use (renewal refused): going back to login is the only
  // honest way out. Staying on Home would show the package's sample catalog as
  // if it were the person's.
  if (!session_logged_in()) {
    invalidateProfile();
    screen = SCREEN_LOGIN;
    backup_look();
    login_start();
    return;
  }

  // Trakt and Simkl links advance EVERY frame, on any screen: both poll.
  // MEASURED on the TV: these two lines lived inside the profile screen's `if`
  // (the indentation was misleading), so polling only ran there — in Settings,
  // where linking happens, "Waiting for authorization" never moved even after
  // the person had authorized on the phone.
  trakt_auth_step((unsigned)now);
  trakt_mark_pump((long)time(NULL));
  trakt_ratings_pump((long)time(NULL));
  dropped_pump((long)time(NULL));
  simkl_auth_step((unsigned)now);

  if (screen == SCREEN_CHOICE_PROFILE) {
    // Home keeps loading behind this screen. No long OK or context menu from
    // the previous profile may survive this transition.
    home_cancel_interaction();
    ctx_close();
    sync_step((unsigned)now);
    // HOME KEEPS BUILDING BEHIND THE QUESTION.
    //
    // home_update() starts with syncRows(), which turns the catalog into rows.
    // Without this line, the catalog arriving from cache and network while the
    // picker is up would sit still, and Home would only start building AFTER
    // the choice — the question would cost startup the seconds the 844 ms cache
    // exists to save. It costs one update without drawing: the picker is opaque
    // and Home isn't painted here (see drawScreens).
    home_update(dt, now);
    profile_picker_update(dt, now);
    if (profile_picker_asked_repeat()) { sync_start(); return; }
    if (profile_picker_wants_quit()) {
      if (profile_picker_mode_manage()) {
        profiles_keep_active();
        profile_picker_resume_active();
        screen = SCREEN_SETTINGS;
        menu_set_dest(MENU_SETTINGS);
        return;
      }
      if (profileSwapByBar) {
        profileSwapByBar = 0;
        profiles_keep_active();
        profile_picker_resume_active();
        screen = profileBackScreen;
        menu_set_dest(screen == SCREEN_SETTINGS ? MENU_SETTINGS :
                            screen == SCREEN_SEARCH || screen == SCREEN_FIND ? MENU_FETCH :
                            screen == SCREEN_DISCOVER ? MENU_DISCOVER :
                            screen == SCREEN_LIBRARY || screen == SCREEN_YOURS ? MENU_LIBRARY :
                            screen == SCREEN_SCHEDULE ? MENU_SCHEDULE :
                            screen == SCREEN_LIVE ? MENU_LIVE : MENU_START);
        return;
      }
      // Back = "carry on with whoever was there". Only applies when there's a
      // stored choice and it isn't behind a PIN — otherwise Back would enter
      // profile 1 by accident, or be the key to the lock.
      if (profiles_can_dismiss()) {
        profiles_keep_active();
        profile_picker_resume_active();
        // The picker may have stopped the first cycle while it still waited for
        // an answer. Idempotent when it's already running.
        sync_start();
        screen = SCREEN_HOME;
        enteringProfile = 1;
        enteringProfileEm = now;
        cat_swap_resume(NULL, 0);
        sync_step((unsigned)now);
        desc_redo_resume();
        menu_set_dest(MENU_START);
      }
      return;
    }
    if (profile_picker_done()) {
      profileSwapByBar = 0;
      // The profile changed sync's target: running again brings THIS profile's
      // addons and progress, not the previous profile's that the first cycle
      // picked up. Only when it CHANGED: confirming the same profile is the
      // common case now that the screen opens on every startup, and reloading
      // everything there would charge a switch's price on every app launch.
      // THE CYCLE MUST CONTINUE EVEN WHEN THE PROFILE DIDN'T CHANGE, and that's
      // what I got wrong when economizing here.
      //
      // run() STOPS after profiles_pull() when a choice is pending — sync is
      // paused precisely waiting for this screen. If confirming the same
      // profile restarts nothing, the cycle never ends and the account does NOT
      // SYNC the whole session: addons, Trakt and progress stay as in the
      // previous launch's cache. Measured on the owner's TV: they added an
      // addon in the account, confirmed the same profile, and the app kept
      // listing the 4 old addons, with "[sync] cycle interrupted" as the last
      // line. Confirming the same profile is the COMMON case, so the bug hit
      // almost every launch for anyone with more than one profile.
      //
      // What stays conditional on a switch is only the EXPENSIVE part:
      // invalidateProfile() throws away what was loaded, and reapplying
      // settings only makes sense when the target changed.
      if (profiles_active() != profileBefore) {
        invalidateProfile();
        // The plugin list is per profile; don't query the previous profile's
        // sources while the new one's sync is still running.
        plugins_set_list(NULL,0);
        plugins_local_profile(profiles_owner(),profiles_active_plugins());
        sync_reapply_settings();
        // AND THE CONTINUE ROW, which invalidateProfile() doesn't reach.
        //
        // invalidateProfile() only clears the Profile/Stats screen. "Continue
        // watching" is rebuilt by desc_redo_resume(), called in only
        // two places: the end of a playback (player.c) and sync.c, under `if
        // (sync_progress_apply(NULL) > 0)`. And there's the bug: progresso.txt
        // stores ALL profiles in one file, and prog_apply_remote returns 0 when
        // the incoming record isn't newer than the one on disk. Going back to an
        // ALREADY SYNCED profile brings nothing new -> 0 -> the row was never
        // rebuilt and kept showing the previous profile's. Reported by a tester on
        // exp.4: opened on profile 2, switched to 1, and "Continue watching"
        // stayed profile 2's.
        //
        // Here we DON'T ask whether sync brought anything: the profile changed,
        // and that alone makes the row on screen the wrong row. The read itself
        // was always right (prog_read filters by profiles_active()); what was
        // missing was the request to rebuild.
        // The rebuild happens below, after applying the prepared addons.
      }
      // TRAKT AND SIMKL BELONG TO THE PROFILE TOO. The local link was one per
      // device and profile 2 kept profile 1's Trakt — watchlist, history,
      // "continue" and the Trakt rows (owner's report on the C9). Here the
      // previous profile's credential leaves memory and this one's comes in, or
      // none; the account's, if the profile has one, arrives via sync_start
      // below. When either was or became linked, the rows on screen belong to the
      // wrong profile and the whole Home is rebuilt — desc_redo_resume only
      // rebuilds "Continue", and the watchlist and Trakt lists would remain.
      //
      // OUTSIDE the `if` above on purpose: both compare with THEIR own profile,
      // not profileBefore, and return 0 without touching anything when already
      // right.
      restriction_load(profiles_active());
      queue_load(profiles_active());
      sub_pref_load(profiles_active());
      sub_memo_load(profiles_active());
      settings_sync_rating();
      { int tk = trakt_auth_swap_profile(profiles_active());
        int sk = simkl_auth_swap_profile(profiles_active());
        if (sk) simkl_forget();
        if (tk || sk) desc_repeat(); }
      cat_swap_resume(NULL, 0);
      // Reading the list already finished in parallel with the choice. Applying
      // now avoids waiting for a whole sync cycle to use the addon.
      sync_step((unsigned)now);
      desc_redo_resume();
      sync_start();
      screen = SCREEN_HOME;
      enteringProfile = 1;
      enteringProfileEm = now;
    }
    return;
  }

  // One cycle at a time, and only when the account exists. The step is cheap:
  // with no finished thread it does nothing.
  sync_step((unsigned)now);
  if (enteringProfile) {
    home_update(dt, now);
    if (desc_resume_ready(profiles_active(), addons_version()) ||
        now - enteringProfileEm >= 9000u)
      enteringProfile = 0;
    return;
  }

  // THE NETWORK FOUND PROFILES THE CACHE DIDN'T HAVE: ask anyway.
  //
  // app_start already asks this with the on-disk cache, and that's where it
  // goes on every launch after the first. This second door covers the case
  // the cache doesn't: the FIRST time the account is used on this device (or
  // the first after a "sign out"), when what discovers there are two profiles
  // is sync, seconds later. Without it the app would assume profile 1 forever
  // in that first session.
  if (screen == SCREEN_HOME && !player_is_open() && !detail_is_open() &&
      profiles_needs_choose()) {
    screen = SCREEN_CHOICE_PROFILE;
    profileBefore = profiles_active();
    profile_picker_start();
    return;
  }
  // With Home ready, fetch and show only notices for current events. First-run
  // tutorials aren't started automatically.
  if (screen == SCREEN_HOME && homeReady && !player_is_open() && !detail_is_open()) {
    update_verify();
#ifndef NV_LIGHT
    recommend_verify();
#endif
    if (!log_is_open() && !telemetry_is_open() && !pip_intro_is_open()) {
      update_show_if_any();
      if (!update_is_open()) recommend_show_if_any();
      if (!update_is_open() && !recommend_is_open() && !island_on())   // else the clock says it
        schedule_notice_show_if_any();
      if (!update_is_open() && !recommend_is_open() &&
          !schedule_notice_is_open())
        notices_show_if_any();
    }
  }

  // INSTANT RESUME (Roro's pick, 2026-12-07). Focus resting on a spotlight
  // title to resume: its sources are asked in the background (source_cache.h),
  // so Resume finds them ready. Re-armed while it stays, so the list is
  // refreshed before a debrid link could expire; four rounds per title at most.
  { static char ultTarget[64]; static Uint32 ultEm; static int rounds;
    int hi = (screen == SCREEN_HOME && homeReady && !player_is_open()) ? home_hero_resumed() : -1;
    if (hi >= 0) {
      const CatItem *ci = cat_item(hi);
      char target[64] = "";
      int t = 0, e = 0;
      if (ci && !strcmp(ci->kind, "series")) {
        episodeDaResumed(hi, &t, &e);
        if (t > 0 && e > 0) snprintf(target, sizeof target, "%s:%d:%d", cat_id_source(ci), t, e);
      } else if (ci && !strcmp(ci->kind, "movie")) {
        snprintf(target, sizeof target, "%s", cat_id_source(ci));
      }
      if (target[0] && !strncmp(target, "tt", 2)) {
        if (strcmp(target, ultTarget)) { snprintf(ultTarget, sizeof ultTarget, "%s", target); rounds = 0; ultEm = 0; }
        if (rounds < 4 && (!ultEm || now - ultEm >= SOURCE_CACHE_REFRESH_VOD_MS)) {
          source_cache_trigger_vod(target, ci->kind);
          ultEm = now ? now : 1; rounds++;
        }
        if (!addons_busy()) source_cache_advance();
      }
    } else ultTarget[0] = 0;
  }

  // NEXT EPISODE PRELOAD (end-of-episode redesign, 2026-12-07). In the last
  // minutes of an episode, its successor's sources are asked in the
  // background (source_cache.h, the same slot as the spotlight's Resume), so
  // Next episode / the countdown finds them ready instead of searching only
  // after this one ends. Re-armed while the window lasts, so a debrid link is
  // never near expiry; four rounds per episode at most.
  { static char ultNext[64]; static Uint32 nextEm; static int roundsP;
    const CatEp *px = NULL;
    const CatItem *ci = NULL;
    if (player_is_open() && !player_loading() && waitingSource == 0 &&
        !player_id_channel()[0]) {
      ci = cat_item(player_index());
      if (ci && !strcmp(ci->kind, "series")) px = player_next_episode();
    }
    if (px && player_preload_next()) {
      char target[64];
      snprintf(target, sizeof target, "%s:%d:%d", cat_id_source(ci), px->season, px->episode2);
      if (!strncmp(target, "tt", 2)) {
        if (strcmp(target, ultNext)) { snprintf(ultNext, sizeof ultNext, "%s", target); roundsP = 0; nextEm = 0; }
        if (roundsP < 4 && (!nextEm || now - nextEm >= SOURCE_CACHE_REFRESH_VOD_MS)) {
          printf("[posplay] preloading sources for %s\n", target);
          source_cache_trigger_vod(target, "series");
          nextEm = now ? now : 1; roundsP++;
        }
        if (!addons_busy()) source_cache_advance();
      }
    } else if (!player_is_open()) ultNext[0] = 0;
  }

  // NEW-EPISODE CHECK FOR THE BELL. The Agenda screen was the only thing that
  // refreshed followed series, so the bell never learned about an episode
  // unless that screen was opened. Every 30 min on the home (first 20 s after
  // it is up) rebuild the followed list and fetch stale records (> 12 h);
  // rebuild again when that fetch finishes. notices.c reads the list.
  // Since 1.5.85 the first pass starts as soon as Home is up (it fed the
  // Schedule row late: Roro scrolled down before it had filled in), and a
  // series that JOINS the list later (Continue watching arrives from Trakt
  // after startup) is fetched when it joins, not 30 min later.
  { static Uint32 ultSchedule; static int versionView = -1;
    static unsigned revView, savedView;
    static Uint32 ultList;
    // What is saved, and the marks of it on the catalog. When discovery republishes, a title is
    // for a moment on the catalog without its mark: a list made just then had lost the saved
    // films, and nothing made it again for half an hour.
    unsigned savedNow = cat_revision_items() * 134775813u ^ saved_revision() * 1664525u;
    if (screen == SCREEN_HOME && homeReady && !player_is_open()) {
      if (now - ultSchedule >= 30u * 60u * 1000u || versionView < 0) {
        ultSchedule = now ? now : 1u;
        versionView = schedule_version();
        schedule_start();
        schedule_build();
        revView = schedule_list_revision();
        schedule_update_consecutive();
      } else if (schedule_version() != versionView) {
        versionView = schedule_version();
        schedule_build();
      } else if (savedNow != savedView && now - ultList >= 500u) {
        savedView = savedNow; ultList = now;
        schedule_build();
      } else if (schedule_list_revision() != revView && !schedule_updating()) {
        revView = schedule_list_revision();
        schedule_update_consecutive();   // only what is missing or stale
      }
    } }

  // FOLLOWED MOVIES ARRIVING ON STREAMING (arrival.c, for the bell). Once a
  // minute on the home: movies join the list as the watchlist arrives, and
  // only the ones never checked or checked > 12 h ago go to the network.
  { static Uint32 ultArrival;
    if (screen == SCREEN_HOME && homeReady && !player_is_open() &&
        (!ultArrival || now - ultArrival >= 60u * 1000u)) {
      ultArrival = now ? now : 1u;
      arrival_update();
    } }
  arrival_step();

  // It's the automatic cycle — never with the player open: a burst of HTTP
  // mid-video competes with the decoder for CPU and network.
#ifndef NV_LIGHT
  if (!player_is_open()) sync_periodic((unsigned)now);
#endif
  // "CONTINUE WATCHING" GOES STALE (issue #66, "it's not updating"). The row
  // was only rebuilt at startup, on leaving the player and on profile switch;
  // whoever watched on the phone saw the TV stuck on what it had in the
  // morning. Every 10 min on Home, with no player and no detail page, only THAT
  // row is rebuilt (desc_redo_resume: playback + Trakt history and account
  // progress, on a thread; cat_swap_resume only touches it). It's not the whole
  // discovery cycle.
  { static Uint32 ultResume;
    if (!ultResume) ultResume = now;
    if (screen == SCREEN_HOME && homeReady && !player_is_open() && !player_mini_active() &&
        !detail_is_open() && now - ultResume >= 10u * 60u * 1000u) {
      ultResume = now;
      printf("[home] 10 min on home: redoing Continue watching\n"); fflush(stdout);
      desc_redo_resume();
    } }

  // THE LOCAL LIST MUST SURVIVE THE CATALOG REPUBLISH.
  //
  // cat_set_all clears `inList` on every item, and discovery calls it several
  // times per cycle. Without this line the saved title showed for a few seconds
  // and vanished by itself — exactly the bug account_lib_reconcile had already
  // fixed for the account library (its call lives in sync.c, at the end of the
  // cycle; this one must be per frame because the local list also changes by the
  // owner's actions, not only when sync ends).
  saved_reconcile();
  savedMarks();

  // During the check, don't replace the list the workers query.
  if (waitingSource != 2) addons_state();
  swapOfTitleIfRequested();
  markWatchedIfRequested();
  if (atomic_load_explicit(&profileLoad, memory_order_acquire) == 2) {
    ProfileData snapshot; int success;
    pthread_mutex_lock(&profileLock); snapshot=profilePending; success=profileSuccess; pthread_mutex_unlock(&profileLock);
    if (success) profile_set_data(&snapshot);
    else if (!trakt_active()) profile_set_state(PROFILE_STATE_DISCONNECTED,
                                                    "Trakt disconnected. Link the account to see your profile.");
    else profile_set_state(PROFILE_STATE_UNAVAILABLE,
                               "Profile unavailable. Your last summary is still safe, if there is one.");
    atomic_store_explicit(&profileLoad, 0, memory_order_release);
  }
  if (screen == SCREEN_PROFILE && profile_asked_update()) requestProfile();
  // Title chosen in the Saved panel. It hands over the IMDb id, not an index:
  // its list includes titles NOT in the catalog (from the local file, see
  // saved_panel.c), and an index for those doesn't exist. With no item in the
  // catalog, ask discovery for the title — the same path profile.c and social.c
  // already use for an id only they know.
  // Actions requested by the notice center: open Saved (recommendation) or the
  // update card. The title (schedule) follows the contract below.
  if (menu_asked_notices() && !notices_is_open()) notices_open();
  { int c = notices_asked();
    if (c == NOTICES_OPEN_SAVED && !spanel_is_open()) spanel_open();
    else if (c == NOTICES_OPEN_UPDATE) update_open(); }
  // A title opened from the Saved panel: Back is the panel, on that same row.
  { static int wasDetail;
    int d = detail_is_open();
    if (!d && wasDetail) {
      if (panelReturn && panelHere())
        spanel_reopen();
      panelReturn = 0;
    }
    wasDetail = d; }
  if (!detail_is_open() && !player_is_open()) {
    const char *target = spanel_asked_open();
    if (target) panelReturn = 1;
    if (!target) target = recommend_asked_open();   // same contract, another origin
    if (!target) target = notices_asked_open();
    const char *kindTarget = NULL;
    if (!target && screen == SCREEN_SCHEDULE) {
      target = schedule_ui_asked_open();
      if (target) kindTarget = schedule_ui_asked_kind();
    }
    if (!target && openTest[0]) { target = openTest; openTest[0] = 0; }
    if (!target) target = screensaver_asked_open();   // OK on a screensaver picture
    if (target && target[0]) {
      int k = cat_index_by_imdb(target);
      if (k >= 0) { openByIndex(k); if (notices_asked_play()) detail_request_play(); }
      else if (!strncmp(target, "tmdb:", 5) && kindTarget)
        desc_request_title_tmdb(atol(target + 5), kindTarget);
      else desc_request_title(target);
    }
  }

  if (screen==SCREEN_HOME) {
    CatItem person;
    if(home_asked_person_social(&person)) {
      social_open(&person);swapScreen(SCREEN_SOCIAL);
    }
  }
  if (screen == SCREEN_HOME && home_asked_schedule()) {
    swapScreen(settings_three_places() ? SCREEN_YOURS : SCREEN_SCHEDULE);
    menu_set_dest(MENU_SCHEDULE);
  }
  if (screen==SCREEN_HOME && home_asked_social()) {
    swapScreen(SCREEN_SETTINGS);menu_set_dest(MENU_SETTINGS);
  }
  // Channels still open their schedule from Home, even without a separate TV
  // Guide tab in the main navigation.
  { char gid[80] = "";
    if (screen == SCREEN_HOME && home_asked_guide(gid, sizeof gid)) {
      swapScreen(SCREEN_GUIDE);
      menu_set_dest(MENU_START);
      if (gid[0]) guide_focus_id(gid);
    } }
  // The addon list was opened FROM Settings, so its Back returns to Settings.
  // Landing on Home here would make the person redo the whole path just to turn
  // on two addons in a row.
  if (screen == SCREEN_ADDONS && addons_ui_wants_quit()) {
    swapScreen(SCREEN_SETTINGS); menu_set_dest(MENU_SETTINGS);
    if (leftByUp && sidebar_allowed()) menu_open();
    leftByUp = 0;
  }
  if (screen == SCREEN_SETTINGS && settings_asked_addons()) {
    addons_ui_open();
    swapScreen(SCREEN_ADDONS);
  }
  if (screen == SCREEN_SETTINGS && settings_asked_plugins()) {
    addons_ui_open_plugins();
    swapScreen(SCREEN_ADDONS);
  }
  if (screen == SCREEN_SETTINGS && settings_asked_swap_profile()) {
    invalidateProfile();
    screen = SCREEN_CHOICE_PROFILE;
    profileBefore = profiles_active();
    profile_picker_start_manage();
    return;
  }
  int profileOfMenu = menu_asked_swap_profile();
  if (profileOfMenu) {
    profileBackScreen = screen;
    profileSwapByBar = 1;
    profileBefore = profiles_active();
    screen = SCREEN_CHOICE_PROFILE;
    profile_picker_start_swap_to(profileOfMenu - 1);
    return;
  }
  if (menu_asked_manage_profiles()) {
    profileSwapByBar = 0;
    profileBefore = profiles_active();
    screen = SCREEN_CHOICE_PROFILE;
    profile_picker_start_manage();
    return;
  }
  if (screen == SCREEN_SETTINGS && settings_asked_diagnostics()) {
    diagDaHome = 0;
    swapScreen(SCREEN_DIAGNOSTICS);
  }
  // THE SPEED TEST SHORTCUT (Settings › Diagnostics, just below diagnostics):
  // the same screen, already in the test, with no intro or goal. The request
  // goes BEFORE the switch because diagnostics_start reads it. Back from the
  // result leaves the screen, and diagDaHome = 0 returns to Settings.
  if (screen == SCREEN_SETTINGS && settings_asked_speed()) {
    diagDaHome = 0;
    diagnostics_open_speed();
    swapScreen(SCREEN_DIAGNOSTICS);
  }
  // Diagnostics starts in Settings; going back should return the person to the
  // same menu spot so they can check or change the rest of the profile. Opened
  // from the 1.4.2 card (diagDaHome), Back returns to Home, where the person
  // came from.
  if (screen == SCREEN_DIAGNOSTICS && diagnostics_wants_quit()) {
    if (diagDaHome) {
      swapScreen(SCREEN_HOME);
      menu_set_dest(MENU_START);
    } else {
      swapScreen(SCREEN_SETTINGS);
      menu_set_dest(MENU_SETTINGS);
    }
    diagDaHome = 0;
  }

  // Off Home, Back has somewhere to go: Home. Only there does it close the app.
  if (screen != SCREEN_HOME) {
    int close_ = (screen == SCREEN_EXPLORE   && explore_wants_quit())
              || (screen == SCREEN_GUIDE       && guide_wants_quit())
              || (screen == SCREEN_SEARCH      && search_wants_quit())
              || (screen == SCREEN_DISCOVER && showcase_wants_quit())
              || (screen == SCREEN_LIBRARY && library_wants_quit())
              || (screen == SCREEN_SCHEDULE     && schedule_ui_wants_quit())
              || (screen == SCREEN_FIND        && find_wants_quit())
              || (screen == SCREEN_YOURS       && yours_wants_quit())
              || (screen == SCREEN_PROFILE      && profile_wants_quit())
              || (screen == SCREEN_SOCIAL      && social_wants_quit())
              || (screen == SCREEN_SETTINGS    && settings_wants_quit())
              || (screen == SCREEN_DIAGNOSTICS && diagnostics_wants_quit());
    if (close_) {
      // UP at the edge opens the bar over the current screen. Back goes to Home.
      if (leftByUp && sidebar_allowed()) {
        menu_open();
      } else if (yours_waiting() && settings_three_places() &&
                 (screen == SCREEN_LIBRARY || screen == SCREEN_SCHEDULE)) {
        swapScreen(SCREEN_YOURS);        // it was Yours that opened the full page
      } else {
        swapScreen(SCREEN_HOME);
        menu_set_dest(MENU_START);
      }
      leftByUp = 0;
    }
  } else if (home_wants_quit()) {
    quit = 1;
  }

  if (menu_changed_dest()) {
    switch (menu_dest()) {
      case MENU_FETCH:     swapScreen(settings_three_places() ? SCREEN_FIND : SCREEN_SEARCH); break;
      case MENU_DISCOVER: swapScreen(SCREEN_DISCOVER); break;
      case MENU_LIBRARY: swapScreen(settings_three_places() ? SCREEN_YOURS : SCREEN_LIBRARY); break;
      case MENU_SCHEDULE:     swapScreen(SCREEN_SCHEDULE);     break;
      case MENU_SETTINGS:    swapScreen(SCREEN_SETTINGS);    break;
      case MENU_LIVE:        if (live_tv_corner()) live_tv_back(); else swapScreen(SCREEN_LIVE); break;
      default:              swapScreen(SCREEN_HOME);       break;
    }
  }
  // LIVE TV: where its page wants to go, and the page coming back when the corner grew whole.
  if (screen == SCREEN_LIVE) {
    switch (live_tv_asked()) {
      case LIVE_TO_BAR: if (sidebar_allowed()) menu_open(); break;
      case LIVE_HOME:   swapScreen(SCREEN_HOME); menu_set_dest(MENU_START); break;
      case LIVE_ADD:    live_add_open(); break;
      default: break;
    }
  } else if (live_tv_asked_page()) {
    if (detail_is_open()) detail_close_now();
    if (menu_is_open()) menu_close();
    swapScreen(SCREEN_LIVE);
    menu_set_dest(MENU_LIVE);
  }
  if (screen == SCREEN_YOURS) {
    YoursPage p = yours_asked_page();
    if (p == YOURS_LIBRARY || p == YOURS_LISTS) {
      swapScreen(SCREEN_LIBRARY);
      if (p == YOURS_LISTS) library_open_lists();
    } else if (p == YOURS_HISTORY) {
      swapScreen(SCREEN_SCHEDULE);
      schedule_ui_open_tab(1);
    }
  }
  // Requests to open a title, from any screen.
  if (!detail_is_open() && !player_is_open()) {
    int idx = -1;
    HomeItem it;
    if (screen == SCREEN_HOME && home_asked_open()) {
      if (home_item_focused(&it)) openTitle(&it);
    } else if (screen == SCREEN_EXPLORE && explore_asked_open(&idx)) {
      openByIndex(idx);
    } else if (screen == SCREEN_HOME && home_asked_play()) {
      // OK on the resume card with "OK on card" = Resume (issue #93): opens the
      // title page AND asks for playback in the same pass. The page stays open
      // underneath — Back from the player lands on it, as the owner expects.
      if (home_item_focused(&it)) {
        // The episode to play is the one the CARD showed, not what the detail
        // page
        // would guess: for a series the card may announce the NEXT episode
        // (resume_draw swaps S/E for next_to_item when the seeded one already
        // finished), and episodeTarget would land on another number — or none,
        // because the episode list hasn't arrived from the network yet.
        cwPlayT = cwPlayE = 0;
        if (!home_asked_episode(&cwPlayT, &cwPlayE)) episodeDaResumed(it.idx_, &cwPlayT, &cwPlayE);
        openTitle(&it);
        detail_request_play();
      }
    } else if (screen == SCREEN_SEARCH && search_asked_open(&idx)) {
      // The search may receive another addon row between the OK and this frame.
      // The requested index is the user's choice; the HomeItem from the last
      // draw only serves to animate the transition when it's still the same
      // title.
      if (search_item_focused(&it) && it.idx_ == idx) {
        const CatItem *c = cat_item(idx);
        if (c) {
          // A new remote batch may have swapped the catalog block since the
          // draw. Reuse the rectangle, but read current art/text.
          it.art_img = c->backdrop[0] ? c->backdrop : c->poster;
          it.title_text = c->title_text;
          it.genre_name = c->genre_name;
          it.meta = c->meta;
          openTitle(&it);
        } else openByIndex(idx);
      } else openByIndex(idx);
    } else if (screen == SCREEN_FIND && find_asked_open(&it)) {
      openTitle(&it);
    } else if (screen == SCREEN_YOURS && yours_asked_open(&it)) {
      openTitle(&it);
    } else if (screen == SCREEN_DISCOVER && showcase_asked_open(&idx)) {
      openByIndex(idx);
    } else if (screen == SCREEN_LIBRARY && library_asked_open(&idx)) {
      openByIndex(idx);
    } else if (screen == SCREEN_PROFILE) {
      ProfileHighlight p;
      if (profile_item_selected(&p) && p.id[0]) {
        idx = cat_index_by_imdb(p.id);
        if (idx >= 0) openByIndex(idx); else desc_request_title(p.id);
      }
    } else if (screen == SCREEN_SOCIAL) {
      SocialItemSelected s;
      if (social_item_selected(&s) && s.imdb[0]) {
        idx=cat_index_by_imdb(s.imdb);
        if(idx>=0)openByIndex(idx); else desc_request_title(s.imdb);
      }
    }
  }

  // Detail page buttons: the router knows the player and library exist, not the
  // detail page.
  if (detail_is_open()) {
    // Play without choosing = automatic mode: the stream_auto rule
    // (source_rank.h) decides alone. Without a
    // list, the player opens without video instead of not opening — a screen
    // saying there's no source is better than a button that seems not to
    // respond. When opening a title, ask for sources RIGHT AWAY — the search
    // takes seconds and waiting for the user to press Play before starting
    // would make the first playback look frozen.
    // The trigger is the ID, not the title index. With the index, switching
    // EPISODE didn't repeat the search and the list stayed the previous
    // episode's — half a fix would be worse than none, because the screen would
    // show one episode's sources under another's name.
    // AND AGAIN WHEN THE ADDON LIST CHANGES. Measured on the C9 (20/09/2026): a
    // title opened 3 s after startup queried the package's 4 addons ("total
    // 0"), the account list arrived at 5 s with 12, and nobody repeated the
    // query — the sources sheet stayed empty until switching titles.
    { static char lastTarget[32] = "";
      static unsigned lastVersion = 0, lastVersionPlugins = 0;
      static int lastHide = -1;   // the list went through "Hide bad sources"
      int i = detail_index();
      const CatItem *ci = cat_item(i);
      char target[32];
      idOfTarget(ci, target, sizeof target);
      if (!player_is_open() && waitingSource != 2 && ci && ci->imdb[0] &&
          (strcmp(target, lastTarget) || (detail_is_open() &&
            (lastVersion != addons_version() || lastVersionPlugins != plugins_version() ||
             lastHide != settings_hide_bad_sources() || askAgain)))) {
        if (!strcmp(target, lastTarget)) printf("[addons] list changed: redoing the source search for %s\n", target);
        snprintf(lastTarget, sizeof lastTarget, "%s", target);
        lastVersion = addons_version();
        lastVersionPlugins = plugins_version();
        lastHide = settings_hide_bad_sources();
        askAgain = 0;
        { stream_set_target(target); addons_fetch(target, ci->kind); }
        // Episodes of the open title, in the season where the owner stopped.
        // Comes from the
        // network right away: storing the episode list of 40 titles in the
        // package went stale with every new season.
        // For a MOVIE the same thread fetches /meta/movie when the catalog
        // doesn't yet
        // have the cast: that's where the page's actors, direction and genres
        // come from. Uncertain type ("anime" from AIOMetadata) too: /meta says
        // whether it's a series, even when the catalog already brought the
        // cast.
        if (!strcmp(ci->kind, "series") || strcmp(ci->kind, "movie") ||
            ci->nCast == 0)
          desc_episodes(i, series_alias_monster_card_season(ci) ? 1 :
                            ci->seasonSource);
        // OpenSubtitles subtitles along with it: there are dozens per title and
        // the search takes seconds. Asking only when the owner opens the tracks
        // sheet would make them wait staring at an empty list.
        addons_fetch_subtitles(target, ci->kind);
      } }
    // "Watch from the beginning" (issue #46) follows the SAME path as the
    // primary; the only difference is the resume lock, armed after the episode
    // becomes final — player_of_start survives late re-calls of
    // player_set_episode.
    int ofStart = detail_asked_of_start();
    int play = detail_asked_play();
    // Play on what is already in the corner: the full screen, not a second start.
    if (play && !ofStart && player_mini_film()) {
      const CatItem *ci = cat_item(detail_index());
      int t = 0, e = 0;
      detail_ep_focus(&t, &e);
      if (cwPlayT > 0 && cwPlayE > 0) { t = cwPlayT; e = cwPlayE; }
      if (ci && player_mini_is(ci->imdb, t, e)) { cwPlayT = cwPlayE = 0; cornerBack(); play = 0; }
    }
    if ((play || ofStart) && waitingSource != 2) {
      // The screen opens RIGHT AWAY, in the "opening source" state, and the
      // choice happens afterwards. Choosing first would leave the button
      // unresponsive for seconds, and choosing without checking delivered
      // debrid's notice video — which plays normally and so passes for success.
      const CatItem *ci = cat_item(detail_index());
      clearSourceVOD();
      player_open(detail_index(), NULL);
      episodeOfDetail();
      // Direct CW (issue #93): the episode the card announced wins over what
      // episodeTarget resolved — it's the only faithful copy of "the card's
      // S/E" while the episode list is still on its way.
      if (cwPlayT > 0 && cwPlayE > 0) {
        player_set_episode(cwPlayT, cwPlayE);
        cwPlayT = cwPlayE = 0;
      }
      if (ofStart) player_of_start();
      // The episode only becomes final AFTER the player opens. Always redo the
      // subtitle request at that point; the prefetch search may have started on
      // the previously focused episode and the worker now switches to the
      // newest request without publishing old results.
      if (ci && ci->imdb[0]) {
        char targetSub[64]; targetPlayer(targetSub, sizeof targetSub);
        addons_fetch_subtitles(targetSub, ci->kind);
      }
      // RENEWS BY AGE **AND BY OWNER** (issue #101).
      //
      // The target changed too: it was idOfTarget(), the episode IN FOCUS on
      // the page, and what plays isn't always that — "Resume" and the Continue
      // watching card open another episode (cwTocar/episodeOfDetail, just
      // above), and the search went out for a different id from what would
      // play. targetPlayer reads the already-final episode, after player_open.
      //
      // And the condition is no longer just the clock: the list could be 3 s
      // old and belong to the previous episode, and then nothing redid it. Age
      // covers the signed link that expires; owner covers the wrong episode.
      // Two different things.
      { char targetP[64]; targetPlayer(targetP, sizeof targetP);
        if (ci && ci->imdb[0] && targetP[0] &&
            (stream_age_ms() > NV_LINK_VALID_MS || !stream_list_of_target(targetP))) {
          printf("source: list from %ums%s, renewing (%s)\n",
                 (unsigned)stream_age_ms(),
                 stream_list_of_target(targetP) ? "" : " and for another target", targetP);
          stream_set_target(targetP);
          addons_fetch(targetP, ci->kind);
        } }
      waitingSource = 1;
    }
    if (detail_asked_mark()) {
      // Toggles on Trakt AND the local mirror. The starting state comes from
      // ci->inList, which discovery filled from the real watchlist; without it
      // the button added a title that was already there.
      int i = detail_index();
      const CatItem *c = cat_item(i);
      // THE INTENT IS CAPTURED BEFORE ANY WRITE, and all three writes use the
      // SAME value. Before, each line re-read `c->inList`, and the second
      // already read the field the first had changed — "+" sent Trakt the
      // opposite of what it wrote to the local mirror whenever the order
      // changed. It's the same discipline ctxmenu.c already applies (and that
      // the contract test enforces there).
      int enter = c ? !c->inList : 0;
      // LOCAL ALWAYS, and first. It's the only target that survives closing the
      // app without depending on any account; see saved.h. Without this,
      // someone without Trakt linked pressed "+" and saved nothing.
      if (c && enter) { undo_forget(c->imdb); if (!strcmp(c->kind, "series")) dropped_back(c->imdb); }
      if (c) saved_set(c, enter);
      // TRAKT ONLY IF THE PERSON ASKED. The choice comes from the first-run
      // explainer and stays in Settings › Interface and account ("Where +
      // saves"). The default is on, so nothing changes for existing users.
      // UNSAVING goes out later, when the Undo pill is gone (undo.c).
      if (c && c->imdb[0] && !enter)
        undo_offer_unsave(c->imdb, c->kind,
          (settings_saved_no_trakt() && trakt_active() ? UNDO_TRAKT : 0) |
          (settings_saved_no_simkl() && simkl_active() &&
           simkl_in_plantowatch(c->imdb) ? UNDO_SIMKL : 0));
      if (c && c->imdb[0] && enter && settings_saved_no_trakt())
        trakt_watchlist(c->imdb, enter);
      // SIMKL, by the same rule (issue #110). Without a link nothing goes out and
      // the log says so — the Library and the Saved panel say "Link Simkl in
      // Settings" (simkl.h), and the title stayed in this TV's list anyway.
      if (c && c->imdb[0] && enter && settings_saved_no_simkl()) {
        if (!simkl_active()) printf("[simkl] + no link: only in this TV's list\n");
        else simkl_list_kind(c->imdb, c->kind, enter);
      }
      // EVERY COPY of the title, and only then the Library: rebuilt before the
      // mark changed, it kept showing what had just been unsaved.
      if (c) { cat_set_in_list(i, enter); cat_set_in_list_imdb(c->imdb, enter); }
      library_toggle_list(i);
    }
    if (detail_asked_sources()) {
      // The remembered one is located BEFORE opening, so the sheet draws the
      // mark on the first frame. It's just a scan of the in-memory list.
      char base[24];
      idBaseOfTitle(base, sizeof base);
      stream_prefer(base[0] ? source_pref_choose(base) : -1);
      openSourcesOfTitle();
    }
  }
  // Choosing a source on the sheet starts playback of IT. Switching source with
  // the player already open works too: closes the current session and opens the
  // new one, otherwise two would be stuck in the same pipeline.
  // The search started by Play finished: now CHECK the sources, in order, until
  // one leads to the file — and only then start the video.
  if (waitingSource == 1 &&
      (addons_state() != ADD_FETCHING || stream_n() > 0)) {
    unsigned gen = newGenSource();
    waitingSource = 2;
    sourceRequestGen = gen;
    clearSourcePending();
    sourceChosen = -2;
    if (player_id_channel()[0]) {
      // Channel: each candidate's playlist is checked in parallel (costs half a
      // second per dead source) and the first LIVE one goes in, in addon order.
      // Without this the first in the list went in unchecked, and each dead one
      // cost the watchdog's 12 s below — measured: 12, 24, 36, 48, 60 s on a
      // channel with six dead, almost two minutes until playing.
      //
      // None live is NOT a reason to give up: it may have been network
      // slowness, and the first in the list with the usual watchdog is better
      // than an error screen. Hence the fallback.
      if (xtream_e_id(player_id_channel())) {
        sourceChosen = resolveChannelXtream();
        channelSourceDeadline = CHANNEL_SOURCE_DEADLINE_MS;
      } else if (stalker_e_id(player_id_channel())) {
        // ONE source, and it was just born: there's no list to check nor
        // ranking to apply. create_link blocks for hundreds of ms, so capture
        // the id and keep the network off the drawing thread. No `return` on
        // purpose — the block below starts the video, the same as the other
        // paths.
        if (requestSourceJob(FJOB_STALKER, gen, player_id_channel(), 0) < 0)
          sourceChosen = -1;
        channelSourceDeadline = CHANNEL_SOURCE_DEADLINE_MS;
      } else {
        int r = requestSourceJob(FJOB_CHANNEL, gen, NULL, 0);
        if (r < 0) sourceChosen = stream_auto();
        channelSourceDeadline = CHANNEL_SOURCE_DEADLINE_MS;
      }
      channelSourceSince = SDL_GetTicks();
    } else {
      // THIS TITLE'S REMEMBERED SOURCE GOES TO THE FRONT OF THE QUEUE (issues
      // #56/#57).
      //
      // HERE and not on the button: the list only exists after the addons
      // answer, and this is the only point ALL source-asking paths pass through
      // — Play/Resume on the detail page, "watch from the beginning", switching
      // episode on the sheet, and the automatic next episode. One place is what
      // stops the fix from working on three screens and missing on the fourth.
      //
      // Nothing remembered returns -1, stream_prefer(-1) turns it off, and the
      // check runs exactly as before. Someone who never opened the sources
      // sheet sees no difference.
      char base[24];
      int remembered;
      idBaseOfTitle(base, sizeof base);
      remembered = base[0] ? source_pref_choose(base) : -1;
      stream_prefer(remembered);
      // THE PERSON CHOOSES, when they asked for that in Settings.
      //
      // The sheet opens HERE and not on the button for the same reason the
      // remembered source is applied here: before this line the list doesn't
      // exist — the addons just answered. Opening on the button would show an
      // empty sheet.
      //
      // The channel branch is left out on purpose (it's in the `if` above):
      // a sheet between zaps is the opposite of what live TV wants, and there
      // the choice is already made by the playlist that answers.
      //
      // ISSUE #62: WITH "CHOOSE THE SOURCE ON PLAY" ON, "RESUME" OPENED THE
      // SHEET AGAIN. The person had already chosen this title's source on the
      // sheet — and the choice is stored (fontepref) and present in the current
      // list. Asking again is what the reporter called "the old bug": the
      // setting wants the PERSON to choose, and they chose. It only asks when
      // there's no remembered choice that fits this list; switching source is
      // still one hold away (episode menu, hold on the primary button).
      if (settings_source_manual() && stream_n() > 0 && remembered < 0) {
        waitingSource = 0;
        sheetToPlay = 1;
        openSourcesOfTitle();
      } else if (requestSourceJob(FJOB_ADDON, gen, NULL, 0) < 0) {
        waitingSource = 0; player_error_source();
      }
    }
  }
  if (waitingSource == 2 && sourceChosen != -2) {
    const Stream *s = sourceChosen >= 0 ? stream_item(sourceChosen) : NULL;
    waitingSource = 0;
    printf("auto (verified): %s\n", s ? s->label2 : "(no source works)");
    // The HDR/DV assertion goes BEFORE playing: it's what the ACB bind
    // describes to tv.display. Without this the C9 shows everything mapped to
    // SDR.
    if (s) video_set_dv(s->dolbyVision);
    if (s) video_set_film(s->dolbyVision || s->facts.truehd);
    if (s) video_set_headers(s->headers);
    // Announces the CONTAINER the same way: that's what skips the Matroska
    // probe on a file that would never have such a header.
    if (s) video_set_mp4(s->mp4 || strstr(s->url, ".mp4") != NULL);
    milestone(s ? "fonte escolhida" : "nenhuma fonte serve");
    // No source and a debrid refused the ACCOUNT (403 for plan/limit, log
    // 1541): says which in the log, which is where "the addon didn't have it"
    // is told apart from "TorBox didn't allow it". See debrid_refuses in
    // debrid.h.
    if (!s) { char rec[64];
      if (debrid_refuses(rec, sizeof rec)) printf("[source] debrid refused (%s)\n", rec); }
    // PiP counts as a live session: zapping inside the thumbnail depends on
    // this source arriving — with the old guard it would be discarded.
    if ((player_is_open() || player_mini_active()) && !player_wants_quit()) {
      stream_set_current(sourceChosen);
      if (s) {
        player_set_source(s->url);
        // Played from another source, but a debrid service was left out because
        // the account has no plan: say so once per session, without blocking
        // anything.
        { int new_one = debrid_no_plan_new();
          if (new_one) player_toast(i18n(debrid_no_plan_phrase(new_one)), 7000); }
        if (!player_id_channel()[0]) {
          sourceVODAuto = 1;
          sourceVODAttempts++;
          sourceVODSince = SDL_GetTicks();
        }
        // Armed only in a channel session: the index answers to the dead-source
        // watchdog until the list runs out or the channel changes.
        if (player_id_channel()[0]) { channelSourceIdx = sourceChosen; channelSourceSince = SDL_GetTicks(); }
      }
      // "FIRST IN LIST" CHECKS ONLY ONE (issue #130), so a failed check counts
      // as an attempt from the same budget as a playback
      // that stalls: the next in the list is only checked if it still fits in
      // "Another source if it fails". In "Best source" mode the check already
      // went through its queue, and here it's an error as it always was.
      else if (!player_id_channel()[0] && settings_source_first() &&
               ++sourceVODAttempts < VOD_SOURCE_MAX_ATTEMPTS &&
               stream_auto() >= 0) {
        printf("[source] first in the list didn't work; checking the next one (%d/%d)\n",
               sourceVODAttempts + 1, VOD_SOURCE_MAX_ATTEMPTS);
        (void)requestNextSourceVOD();
      }
      else if (!player_id_channel()[0] && returnToDub()) (void)requestNextSourceVOD();
      else { clearSourceVOD(); errorNoSource(); }
    }
  }

  // A channel source that doesn't open (dead upstream on the proxy) must not
  // leave the owner staring at "loading" forever: when the deadline passes or
  // the source failed, the next one goes in, in ADDON ORDER — its order is its
  // ranking.
  // Applies to the PiP too: the thumbnail with the dead source tries the next.
  // THE ERROR CARD GOES AWAY IF THE VIDEO STARTED MOVING AGAIN — and this runs
  // EVERY frame with the player open, OUTSIDE the channel watchdog below.
  //
  // The first version of this fix (41962e1) lived inside the watchdog, which
  // only runs while channelSourceIdx >= 0. With a single source, the watchdog
  // declares it dead, shows the error, sets channelSourceIdx = -1 and LEAVES THE
  // LOOP — and the fix left with it. MEASURED on the C9 on 18/09 with the owner
  // at the remote: loadCompleted at 596 s, first buffer at 622 s (26 s later),
  // "delivering again" = 0 times in the log, card on screen with audio and
  // currentTime moving behind it.
  //
  // Now the condition is just "the player is open, flagged an error, and the
  // pipeline is delivering". Delivery disproves the card, channel or movie.
  //
  // AND THE VIDEO MUST BE FROM THIS SESSION. MEASURED in log 1518 (webOS 1.4.0):
  // the search ended in "no source works" — no video open — and on the same
  // frame the card went away with "buffer 5596.0s". The buffer was the shared
  // pipeline's (the detail page's HLS trailer had just played), not any player
  // source. Without player_has_video() the person was left on a black screen
  // with no error and no source.
  if ((player_is_open() || player_mini_active()) && player_source_failed() &&
      player_has_video() && video_buffer_end() > 0.5 && !video_failed()) {
    printf("[player] the source is delivering again (buffer %.1fs): clearing the error from the screen\n",
           video_buffer_end());
    fflush(stdout);
    player_clear_error_source();
    channelSourceSince = SDL_GetTicks();
  }
  if (channelSourceIdx >= 0 && (player_is_open() || player_mini_active()) &&
      !player_wants_quit() && player_id_channel()[0]) {
    // STALLED AFTER OPENING counts as dead, and without this it didn't.
    //
    // The deadline above only runs while player_loading(), which is
    // `waitingSource || (withVideo && !video_ready())` — after loadCompleted
    // it's 0 and the deadline branch dies with it. A source that opens and
    // stops delivering midway (upstream dropping, a channel link expiring)
    // triggers neither `paused` nor an error: a frozen picture with
    // video_failed() at 0 forever, and the watchdog looked the other way.
    //
    // video_buffering_ms() is uMS's bufferingStart/bufferingEnd pair, which
    // video.c already received and only logged.
    // OPENING SLOWLY IS NOT DYING. MEASURED on the C9 on 18/09 (Meu Futebol,
    // live HLS at 5.8 Mbps): the pipeline filled 39 s of buffer in ~10 s and
    // ONLY THEN sat another 10 s before the first frame — 20 s from the chosen
    // source to "pipeline hdr". The 12 s deadline declared the source dead,
    // showed the error card, and the "delivering again" fix removed the card
    // right after: an error on screen for a source that was downloading the
    // whole time. A buffer that FILLS is proof of life; the short deadline only
    // applies while nothing arrived. With data and no frame, the long ceiling
    // applies — a uMS that swallows 39 s and doesn't play in 45 s really is
    // stuck.
    Uint32 since = SDL_GetTicks() - channelSourceSince;
    int dead = player_source_failed() || video_failed() ||
        (player_loading() && since > channelSourceDeadline && video_buffer_end() <= 0.5) ||
        (player_loading() && since > CHANNEL_OPENS_CEILING_MS) ||
        video_buffering_ms() > CHANNEL_LOCK_MS;
    if (dead) {
      int next = stream_channel_next(channelSourceIdx);
      const Stream *s;
      // STALKER PORTAL: there's no "next source" — each channel has only one,
      // and what dies isn't the channel, it's the LINK, valid for minutes.
      // Advancing the index here would fall straight into the give-up branch,
      // so the fix is asking for a new link for the SAME channel.
      //
      // With a ceiling: `stalkerAttempts` stops a portal that's down from
      // becoming a create_link loop every 12 s forever. The ceiling resets when
      // the channel changes (channelSourceIdx = -1 in playChannel).
      if (stalker_e_id(player_id_channel())) {
        if (stalkerRenewing) return;
        if (stalkerAttempts < CHANNEL_STALKER_ATTEMPTS) {
          unsigned gen = newGenSource();
          sourceRequestGen = gen;
          sourceChosen = -2;
          stalkerRenewing = 1;
          if (requestSourceJob(FJOB_STALKER, gen, player_id_channel(), 1) >= 0) {
          // The answer is applied in the block above after the join. Meanwhile,
          // the watchdog doesn't fire another request in parallel.
          channelSourceIdx = -2;
          channelSourceSince = SDL_GetTicks();
          printf("[stalker] channel link expired; renewing (%d/%d)\n",
                 stalkerAttempts + 1, CHANNEL_STALKER_ATTEMPTS);
          return;
          }
          stalkerRenewing = 0;
        }
        {
          channelSourceIdx = -1;
          if (player_mini_active()) player_close_mini();
          else player_error_source();
        }
        return;
      }
      // THE SAME URL AGAIN IS NOT "NEXT". MEASURED on the C9 on 19/09 (Fenix
      // TV, channel with 4 sources, two with the same proxy url): the source
      // stalled for 12 s at 600 kbps, the watchdog declared it dead and the
      // "next" was the same url — it reloaded the same slow stream and stalled
      // again. Skip repeats; the list stays in addon order.
      while (next >= 0 && next < stream_n()) {
        const Stream *cand = stream_item(next), *current = stream_item(channelSourceIdx);
        if (!cand || !current || strcmp(cand->url, current->url) != 0) break;
        next = stream_channel_next(next);
      }
      s = (next >= 0 && next < stream_n()) ? stream_item(next) : NULL;
      if (s) {
        printf("[guide] source %d didn't open; trying %d\n", channelSourceIdx, next);
        milestone("canal: fonte morta, proxima");
        stream_set_current(next);
        channelSourceIdx = next; channelSourceSince = SDL_GetTicks();
        // Deadline by the class of the NEXT one, not by "the list already
        // failed once":
        // with all mute, the short one killed the 4K that opens in 11.8 s
        // (25/09).
        channelSourceDeadline = stream_channel_deadline_long(next)
                            ? CHANNEL_SOURCE_DEADLINE_MS : CHANNEL_SOURCE_DEADLINE_CHANGES_MS;
        player_set_source(s->url);
      } else {
        channelSourceIdx = -1;
        // No more sources in the list: full screen gets the usual error; in PiP
        // the thumbnail dies quietly instead of holding a dead frame.
        if (player_mini_active()) player_close_mini();
        else player_error_source();
      }
    }
  }

  refuseWrongLength();
  refuseWrongAudio();
  refuseSilent();
  refuseHeavy();
  tryNextSourceVOD();
  processTorrentJob();

  // OK ON THE ERROR CARD (1.6.22): the source that failed leaves the
  // automatic queue and the next best one plays through the sheet's path.
  if (waitingSource != 2 && player_asked_next_source()) {
    int currentF = stream_current(), nx;
    if (currentF >= 0) stream_auto_delete(currentF);
    nx = stream_auto();
    // After a notice the next one may lead to the same: the app looks where the links go
    // and starts the first that is a video, as Play does.
    if (nx >= 0 && nx != currentF && sourceNoticeCard) {
      clearSourceVOD();
      player_drop_source(NULL);
      (void)requestNextSourceVOD();
    }
    else if (nx >= 0 && nx != currentF) stream_sheet_force(nx);
    else {
      char base[24];
      idBaseOfTitle(base, sizeof base);
      stream_prefer(base[0] ? source_pref_choose(base) : -1);
      openSourcesOfTitle();
    }
  }
  int source2;
  if (waitingSource != 2 && stream_sheet_chose(&source2)) {
    // A COPY: player_set_episode below may throw the list away, and with it the
    // memory of the source that was just picked.
    static Stream chosen;
    const Stream *s = stream_item(source2);
    if (s) { chosen = *s; s = &chosen; }
    sheetToPlay = 0;
    printf("chosen source: %s\n", s ? s->label2 : "?");
    // STORE THE CHOICE, and ONLY the manual one. What autoplay chooses doesn't
    // become
    // a preference: whoever never opened this sheet stays on the scoring rule
    // forever, which is the condition for not breaking the app for someone who
    // never chose anything.
    if (s) {
      char base[24];
      idBaseOfTitle(base, sizeof base);
      if (base[0]) source_pref_store(base, s);
      // THE SHEET'S MARK FOLLOWS THE NEW CHOICE. Without this line, reopening
      // the sheet right after switching source would show "Your previous
      // choice" on the old source — the screen contradicting what the person
      // just did.
      stream_prefer(source2);
    }
    if (s) video_set_dv(s->dolbyVision);
    if (s) video_set_film(s->dolbyVision || s->facts.truehd);
    if (s) video_set_headers(s->headers);
    if (s) {
      waitingSource=0;
      clearSourceVOD();
      int title_text=player_is_open()?player_index():detail_index(), t=0,e=0;
      overKeep = sourceInPlace;
      if (player_is_open()) { player_episode_current(&t,&e); player_end(); }
      else detail_ep_focus(&t,&e);
      { unsigned gen = stream_list_gen();
        player_open(title_text,NULL);
        player_set_episode(t,e);
        // The list was for another numbering of this episode and is gone: the
        // picked source becomes the list, so that the player still knows it.
        if (stream_list_gen() != gen) {
          char target[64];
          targetPlayer(target, sizeof target);
          stream_set_target(target);
          stream_set_list(&chosen, 1);
          source2 = 0;
        } }
      overKeep = sourceInPlace = 0;
      stream_set_current(source2);
      // Qualquer escolha nova invalida a resposta de um torrent anterior.
      torrentSession++;
      if ((!s->url[0] && s->infoHash[0]) || (!strncmp(s->url, "http", 4) && !player_id_channel()[0]))
        requestTorrentChosen(source2);
      else player_set_source(s->url);
      // A manual choice on a channel also goes into the watchdog: a hand-picked
      // live source can die just the same.
      if (player_id_channel()[0]) { channelSourceIdx = source2; channelSourceSince = SDL_GetTicks(); }
    }
  }
  if (waitingSource != 2 && player_asked_sources()) {
    char base[24];
    idBaseOfTitle(base, sizeof base);
    stream_prefer(base[0] ? source_pref_choose(base) : -1);
    openSourcesOfTitle();
  }

  // CHANNEL CHOSEN IN THE GUIDE — full screen or strip, same action: plays
  // directly.
  { CatItem it;
    if (waitingSource != 2 && guide_asked_channel(&it)) playChannel(&it); }
  // THE GUIDE PREVIEW is a "mini in the guide" player session: same source
  // search, same watchdog, and OK on it afterwards only grows the window.
  { CatItem it;
    if (waitingSource != 2 && guide_asked_preview(&it)) {
      float x, y, w, h;
      guide_preview_rect(&x, &y, &w, &h);
      player_mini_no_guide(x, y, w, h);
      player_keep_mini();
      playChannel(&it);
    } }
  if (guide_asked_stop_preview() && player_mini_no_guide_active()) player_close_mini();
  // OK on the channel already playing in the preview: full screen grows,
  // WITHOUT loading.
  if (guide_asked_restore() && player_mini_no_guide_active()) {
    player_restore();
    printf("[guide] preview -> fullscreen in the same stream\n");
    fflush(stdout);
  }
  // Blue on the mini guide strip: the full guide, with the channel in the
  // preview.
  if (guide_asked_guide_full() && player_is_open() && player_id_channel()[0]) guideWithChannelNoAr();
  // Preview session with no guide on screen (it left by a path that didn't go
  // through the guide's quit()): don't keep playing hidden.
  if (player_mini_no_guide_active() && !player_window_animating(NULL, NULL, NULL, NULL) &&
      (screen != SCREEN_GUIDE || !guide_is_open()))
    player_close_mini();

  // CH+/- WITH A CHANNEL ON AIR: zap in guide order. The list may not be loaded
  // yet (guide never opened this session): the first key triggers the load and
  // changes nothing, the next one zaps.
  { int dir = player_asked_zap();
    if (dir && player_is_open() && waitingSource != 2) {
      const char *id = player_id_channel();
      CatItem it;
      if (id[0] && guide_zap(id, dir, &it)) playChannel(&it);
      else guide_load();
    } }

  // DOWN/BLUE WITH A CHANNEL ON AIR: the guide overlay opens focused on the
  // playing channel. player_id_channel is the id frozen at opening — the
  // catalog index may already have been remapped by a discovery republish.
  if (player_asked_guide() && player_is_open()) {
    const char *id = player_id_channel();
    guide_overlay_open();
    if (id[0]) guide_focus_id(id);
  }
  if (waitingSource != 2 && stream_sheet_reload()) {
    if (player_is_open()) fetchToPlayer();
    else {
      const CatItem *ci=cat_item(detail_index()); char id[64];
      idOfTarget(ci,id,sizeof id);
      if (ci) { stream_set_target(id); addons_fetch(id,ci->kind); }
    }
  }
  { int t,e;
    if (waitingSource != 2 && episodes_chose(&t,&e) && player_is_open())
      otherEpisode(t, e, 0);
  }
  { int t,e;
    if (waitingSource != 2 && player_asked_next(&t,&e) && player_is_open())
      otherEpisode(t, e, 1);   // same as the Up Next path below
  }
  episodes_update(dt);
  // The player returns 1 for the audio column and 2 for the subtitle one.
  { int q = player_asked_tracks();
    if (q) tracks_open_em(q == 2 ? 1 : 0); }
  tracks_update(dt, now);
  stream_sheet_update(dt, now);
  // FOLHA FECHADA SEM ESCOLHER, com o player esperando por ela. Voltar na
  // folha e "desisti", nao "tente sozinho": abrir a fonte que a pessoa acabou
  // de recusar seria contradizer o gesto.
  //
  // Roro (2026-12-06): it used to land in the player with "Could not open the
  // source", an error for something nobody tried. BACK means "never mind", so
  // close the empty player and return to the screen underneath (the title
  // page, or wherever Play was pressed). Nothing played, so nothing is saved.
  if (sheetToPlay && !stream_sheet_is_open()) {
    sheetToPlay = 0;
    waitingSource = 0;
    if (player_is_open()) {
      printf("[sources] sheet closed without a pick: leaving the player\n");
      player_end();
    }
  }

  // LEAVING THE PLAYER MAY NEED TO REBUILD "CONTINUE WATCHING".
  //
  // Report: "I watch a movie or episode, leave the player, and the title only
  // shows in Continue watching after closing and reopening the app".
  // Exactly right: progress is written at once, but the ROW is built during
  // discovery (montarContinuar), and nothing rebuilt it on leaving.
  //
  // WHY desc_repeat() AND NOT A CHEAP REBUILD, which was my first
  // reflex: montarContinuar calls the network (trakt_resume,
  // trakt_decorate_batch) and uses `static` buffers of the discovery thread —
  // calling it from here would be blocking I/O on the drawing thread AND a race
  // with that thread. desc_repeat() is already the house answer for "this row
  // needs rebuilding": settings.c uses it when the Continue watching SOURCE
  // changes, which is the same problem.
  //
  // ONLY WHEN THE TITLE ISN'T THERE. Continuing something already in the row is
  // the common case, and nothing moved there — paying a whole cycle (~20 s on
  // this TV) on every player exit would charge the common case the price of the
  // rare one. BACK ON A CHANNEL OPENED FROM THE GUIDE: the video shrinks to the
  // guide preview, at once (without waiting for the player UI fade) and without
  // reloading. The corner PiP is for channels opened outside the guide.
  if (player_wants_quit() && player_minimizable() && screen == SCREEN_GUIDE && guide_is_open())
    guideWithChannelNoAr();
  // A FILM OR AN EPISODE THAT IS PLAYING shrinks at once, over the page it came from.
  if (player_wants_quit() && player_film_minimizable()) player_minimize();
  cornerStep();
  if (player_wants_quit() && !player_is_open()) {
    if (player_minimizable()) {
      // A LIVE CHANNEL goes to PiP: the stream sits in a corner of the screen
      // instead of dying. The path below is for movies/series — progress to
      // save and nothing to keep in the corner.
      //
      // The FIRST time it asks: the thumbnail already opens behind the card,
      // and the person decides seeing it work — "keep in the corner" or "close
      // the video". The choice is stored (pip_intro.c).
      int d = pip_intro_decision();
      if (d < 0) { player_minimize(); pip_intro_open(); }
      else if (d) player_minimize();
      else player_end();
    } else {
    leaveTitle();
    }
  }

  cw_service_pump(!player_is_open() && !detail_is_open());
  // A title page or the Library came up: what the phone changed is asked for now, and
  // not at the next round, minutes away.
  { static int was;
    int look = ctx_is_open() ? -1000 : detail_is_open() ? 1 + detail_index()
             : screen == SCREEN_LIBRARY || screen == SCREEN_YOURS ? -(int)screen - 1 : 0;
    if (look != was && look) trakt_watched_look();
    was = look; }
  trakt_watched_pump();
  playerDetails();
  player_update(dt, now);
  detail_update(dt, now);
  menu_update(dt, now);
  // POST-PLAYBACK. The next episode reopens the source search with the new id;
  // the related title leaves the player and opens the detail page, where the
  // owner chooses whether they really want to watch.
  { int t = 0, e = 0;
    if (waitingSource != 2 && posplay_asked_episode(&t, &e) && player_is_open()) {
      // THE SAME PATH as the player's next episode button, just above, and not
      // a shortcut of its own.
      //
      // This block had a short path (build the id by hand and call
      // addons_fetch) that NEVER ran: posplay_event cleared the request when
      // closing the panel, and only the fix in posplay.c opened this gate. Once
      // open, three things the shortcut didn't do started to matter:
      //
      // - player_end SAVES the progress of the episode that ended. Without it,
      //   binge-watching never marked anything watched.
      // - player_set_episode updates epT/epE, the bar label and the
      // intro markers. Without it the player kept claiming to be on the
      // previous episode, and the next player_end would write the
      // NEW episode's progress over the OLD one.
      // - fetchToPlayer asks for SUBTITLES too, and builds the id via
      //   targetPlayer
      // (which already cuts at ':' — what the shortcut reimplemented by hand).
      otherEpisode(t, e, 1);
    } }
  { int i = player_chose_source();
    if (i >= 0) otherSource(i); }
  otherEpisodeStep(dt);
  // WATCH QUEUE (queue.c): a movie that played to its END hands over to the next
  // queued title. Its page opens; in binge mode it also starts playing (below).
  { static int endWatched;
    int end_pos = player_is_open() && player_with_video() && video_finished();
    if (end_pos && !endWatched) {
      const CatItem *ci = cat_item(player_index());
      if (ci && !strcmp(ci->kind, "movie")) {
        const QueueItem *px;
        queue_remove(ci->imdb);
        px = queue_next(NULL);
        if (px) {
          int k;
          snprintf(queueOpen, sizeof queueOpen, "%s", px->imdb);
          queuePlay = queue_binge();
          milestone("fila: proximo titulo");
          player_end();
          // The queue is one evening, not a trail to walk back title by title.
          k = cat_index_by_imdb(px->imdb);
          if (k >= 0) { detail_replace_next(); overSkip = 1; openByIndex(k); overSkip = 0; }
          else desc_request_title(px->imdb);
        }
      }
    }
    endWatched = end_pos; }
  // Up next panel in the player (a movie with titles queued): the person picked
  // one, so it opens and plays right away, binge mode or not.
  { char px[32];
    if (player_is_open() && player_asked_queue(px, sizeof px)) {
      int k;
      snprintf(queueOpen, sizeof queueOpen, "%s", px);
      queuePlay = 1;
      milestone("fila: escolhido no player");
      player_end();
      k = cat_index_by_imdb(px);
      if (k >= 0) { detail_replace_next(); overSkip = 1; openByIndex(k); overSkip = 0; }
      else desc_request_title(px);
    } }
  if (queuePlay && detail_is_open()) {
    const CatItem *d = cat_item(detail_index());
    if (d && !strncmp(d->imdb, queueOpen, strlen(queueOpen))) {
      queuePlay = 0;
      detail_request_play();
    }
  }

  see_all_update(dt, now);
  // The guide publishes the load thread and pumps the EPG even when closed —
  // cheap, and it's what lets CH+/- zapping respond on the second key instead
  // of the twentieth. With the player on a channel, epg_step feeds the "now"
  // banner.
  guide_update(dt, now);
  if (player_is_open()) epg_step();
  ctx_update(dt, now);
  undo_update(dt, now);
  // "Start from beginning" in the Resume row's poster menu: the same path as
  // OK on that card (open the page, play the card's episode), with the
  // resume lock of the "Watch from the beginning" button.
  { int i = ctx_asked_of_start();
    HomeItem it;
    if (i >= 0 && cat_item(i) && !detail_is_open() && !player_is_open()) {
      if (!(screen == SCREEN_HOME && home_item_focused(&it) && it.idx_ == i)) {
        const CatItem *ci = cat_item(i);
        memset(&it, 0, sizeof it);
        it.idx_ = i;
        it.rect = (GfxRect){ NV_SCREEN_W * 0.5f - 124.0f, NV_SCREEN_H * 0.5f - 186.0f,
                             248.0f, 372.0f };
        it.art_img   = ci->poster[0] ? ci->poster : ci->backdrop;
        it.title_text = ci->title_text; it.genre_name = ci->genre_name; it.meta = ci->meta;
      }
      cwPlayT = cwPlayE = 0;
      episodeDaResumed(i, &cwPlayT, &cwPlayE);
      openTitle(&it);
      detail_request_of_start();
    } }
  { int i = ctx_asked_details();
    if (i >= 0) {
      const CatItem *ci = cat_item(i);
      HomeItem it;
      memset(&it, 0, sizeof it);
      it.idx_ = i;
      it.rect = (GfxRect){ NV_SCREEN_W * 0.5f - 124.0f, NV_SCREEN_H * 0.5f - 186.0f,
                           248.0f, 372.0f };
      it.art_img   = ci ? (ci->poster[0] ? ci->poster : ci->backdrop) : NULL;
      it.title_text = ci ? ci->title_text : NULL;
      it.genre_name = ci ? ci->genre_name : NULL;
      it.meta   = ci ? ci->meta : NULL;
      detail_open(&it);
    } }
  // Title chosen in the grid: opens the detail page, as if it came from Home.
  { int idx = see_all_asked_open();
    if (idx >= 0) {
      const CatItem *ci = cat_item(idx);
      // The grid has no source rectangle for the transition to grow
      // from: the card stays on the screen that's leaving. It comes in
      // centered, poster-sized — the detail page covers the screen right after
      // anyway.
      HomeItem it;
      memset(&it, 0, sizeof it);
      it.idx_ = idx;
      it.rect = (GfxRect){ NV_SCREEN_W * 0.5f - 124.0f, NV_SCREEN_H * 0.5f - 186.0f,
                           248.0f, 372.0f };
      it.art_img   = ci ? (ci->poster[0] ? ci->poster : ci->backdrop) : NULL;
      it.title_text = ci ? ci->title_text : NULL;
      it.genre_name = ci ? ci->genre_name : NULL;
      it.meta   = ci ? ci->meta : NULL;
      detail_open(&it);
    } }
  // Off, it returns at once. 2 = the bar over the page has the keys.
  { int n = live_add_kept(); if (n) live_tv_ready(n); }
  if (screen == SCREEN_LIVE) live_add_update(dt);
  live_tv_update(dt, now, screen != SCREEN_LIVE || player_is_open() || detail_is_open() ? 0 : menu_is_open() ? 2 : 1);
  switch (screen) {
    case SCREEN_EXPLORE:   explore_update(dt, now);   break;
    case SCREEN_SEARCH:      search_update(dt, now);      break;
    case SCREEN_DISCOVER: showcase_update(dt, now); break;
    case SCREEN_LIBRARY: library_update(dt, now); break;
    case SCREEN_SCHEDULE:     schedule_ui_update(dt, now);   break;
    case SCREEN_FIND:        find_update(dt, now);         break;
    case SCREEN_YOURS:       yours_update(dt, now);        break;
    case SCREEN_PROFILE:     break;
    case SCREEN_LIVE:        break;
    case SCREEN_SETTINGS:    settings_update(dt, now);    break;
    case SCREEN_DIAGNOSTICS: diagnostics_update(dt, now); break;
    default:              home_update(dt, now);       break;
  }
  // TRAILER NO DESTAQUE: so com a home na frente de tudo. A lista e a mesma
  // ordem de app_event — o que come tecla antes da home tambem esta na
  // frente dela na tela.
  // NO profile_picker_done() HERE: the profile picker always comes with
  // tela = SCREEN_CHOICE_PROFILE, so SCREEN_HOME already says it is gone. That flag
  // only turns on when someone picks in the picker, and with one profile (or a
  // saved choice) app_start goes straight to the Home without it: the hero
  // trailer then never started for the whole session.
  { int light = menu_is_open() || ctx_is_open(), clear =
                     login_done() &&
                     !player_is_open() && !player_mini_active() && !live_tv_has() && !detail_is_open() && !spanel_is_open() &&
                     !see_all_is_open() && !notices_is_open() &&
                     !notices_card_is_open() && !sintro_is_open() && !pip_intro_is_open() &&
                     !whatsnew_is_open() && !whatsnew11_is_open() && !whatsnew12_is_open() &&
                     !whatsnew13_is_open() && !whatsnew131_is_open() && !whatsnew132_is_open() &&
                     !whatsnew133_is_open() && !whatsnew134_is_open() && !whatsnew139_is_open() && !whatsnew1312_is_open() && !whatsnew142_is_open() && !whatsnew148_is_open() && !telemetry_is_open() &&
                     !rec_intro_is_open() && !update_is_open() && !schedule_notice_is_open() &&
                     !recommend_is_open() && !rec_send_is_open() && !tracks_is_open() &&
                     !episodes_is_open() && !stream_sheet_is_open() && !guide_overlay_is_open() &&
                     !log_is_open();
    home_trailer_step(clear && !light && screen == SCREEN_HOME && homeReady, dt, now);
    // Behind Find and Yours too: page_trailer.h.
    clear = clear && (screen == SCREEN_FIND || screen == SCREEN_YOURS);
    page_trailer_step(clear && !light, clear && light, dt, now); }
  trailer_update(now);
  profile_update(dt, now);
  spanel_update(dt, now);
  recommend_update(dt, now);
  rec_send_update(dt, now);
  sintro_update(dt, now);
  whatsnew_update(dt, now);
  whatsnew11_update(dt, now);
  whatsnew12_update(dt, now);
  whatsnew13_update(dt, now);
  whatsnew131_update(dt, now);
  whatsnew132_update(dt, now);
  whatsnew133_update(dt, now);
  whatsnew134_update(dt, now);
  whatsnew139_update(dt, now);
  whatsnew1312_update(dt, now);
  whatsnew142_update(dt, now);
  whatsnew148_update(dt, now);
  telemetry_update(dt, now);
  rec_intro_update(dt, now);
  update_update(dt, now);
  schedule_notice_update(dt, now);
  notices_update(dt, now);
  alerts_update(dt, now);
  island_update(dt, now);
  devmode_step(now);
  trusted_step();
  // A film that plays on from what it has is left alone; one that waits for more is not.
  if (nord_down_step(dt, now, screensaver_active() || crash_is_open() || opening_busy() ||
                     (player_is_open() && !player_loading() && !video_failed() && video_buffering_ms() < 4000u)) &&
      session_logged_in() && screen != SCREEN_LOGIN && screen != SCREEN_CHOICE_PROFILE) {
    printf("[nord] the way is open again: asking for what is missing\n"); fflush(stdout);
    addons_probe_manifests();
    desc_repeat();
    tex_retry_failed();
    askAgain = 1;
  }
  if (backup_step(now)) { setupBack(); nord_all(settings_nord_all()); }
  // Program reminders: only with someone inside the app (not on login nor the
  // profile picker), at most one check per second.
  if (session_logged_in() && screen != SCREEN_LOGIN && screen != SCREEN_CHOICE_PROFILE) {
    char lid[80], lname[120], lbase[600];
    CatItem it;
    glem_step(dt, now);
    // "Watch" on the card: the channel full screen, from wherever the person
    // is.
    if (waitingSource != 2 && glem_asked_watch(lid, sizeof lid, lname, sizeof lname,
                                                     lbase, sizeof lbase) &&
        guide_item_of_channel(lid, lname, lbase, &it)) {
      if (player_mini_active()) player_close_mini();
      playChannel(&it);
    }
  }
  pip_intro_update(dt, now);
  if(screen==SCREEN_SOCIAL) social_update(dt, now);
  if(screen==SCREEN_ADDONS) addons_ui_update(dt, now);
}

// The body of the SCREEN drawing. It moved out of app_draw into its own
// function for
// one reason: the `return`s here (login, profile picker, empty Home state)
// prevented anything from being drawn AFTER them, and the log panel must also
// show on those screens — which are exactly where the app once froze.
// POINTER LAYERS (pointer.h): each sheet or modal that has the keyboard
// discards, before drawing itself, the targets of whoever is underneath — the
// pointer may only focus what the arrows would. The question is the same the
// app_event router asks ("is it open?"), just in drawing order.
#define LAYER_IF(is_open_f) do { if (is_open_f) pointer_layer(); } while (0)

// EVERYTHING BEHIND THE SAVED PANEL: the screen, "See all", the poster with
// menu, the detail page and the side menu. Its own function so spanel_bg can
// paint it directly or only once, inside the still background FBO.
static void drawScreen(Screen_ t, Uint32 now) {
    switch (t) {
      case SCREEN_EXPLORE:   explore_draw(now);   break;
      case SCREEN_GUIDE:       guide_draw(now);       break;
      case SCREEN_SEARCH:      search_draw(now);      break;
      case SCREEN_DISCOVER: showcase_draw(now); break;
      case SCREEN_LIBRARY: library_draw(now); break;
      case SCREEN_SCHEDULE:     schedule_ui_draw(now);   break;
      case SCREEN_FIND:        find_draw(now);          break;
      case SCREEN_YOURS:       yours_draw(now);         break;
      case SCREEN_LIVE:        live_tv_draw(now);       break;
      case SCREEN_PROFILE:     profile_draw(now);     break;
      case SCREEN_SOCIAL:     social_draw(now);     break;
      case SCREEN_ADDONS:     addons_ui_draw(now);   break;
      case SCREEN_SETTINGS:    settings_draw(now);    break;
      case SCREEN_DIAGNOSTICS: diagnostics_draw(now); break;
      default:              home_draw(now);       break;
    }
}

// Draws the crossfade of swapScreen on top of the screen just drawn. Called
// before the detail, menus and the top bar, which stay solid during the fade.
static void drawSwap(Uint32 now) {
  if (!swapPhase) return;
  if (detail_is_open() || see_all_is_open() || player_is_open() ||
      spanel_visible() || anim_policy_reduced || !gfx_snap_ok()) {
    swapPhase = 0;
    return;
  }
  if (swapPhase == 1) {
    // The old screen's state is still intact: screens reset themselves when
    // they OPEN (swapScreen), not when they close.
    // Going on to a third one before the fade was over: with what is left of it.
    int over = swapWas > 0.01f && gfx_snap_begin_over();
    if (!over) gfx_snap_begin();
    gfx_no_crop();
    glClearColor(NV_COLOR_BG_R, NV_COLOR_BG_G, NV_COLOR_BG_B, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    drawScreen(swapOf, now);
    if (over) gfx_snap_draw_alpha(swapWas);
    gfx_no_crop();
    gfx_snap_finish();
    swapPhase = 2;
    swapEm = now;
    swapT = 0.0f; swapHeld = swapWaited = 0; swapRefused = ~txt_refused;
  } else {
    // Progress from the FRAME delta, capped at two 60 Hz frames: the first
    // frame of a new screen is the expensive one (blurred background, text,
    // the extra render above), and on the wall clock that single long frame
    // ate most of the fade, which then looked like the old hard cut.
    Uint32 d = now - swapEm;
    swapEm = now;
    if (d > 33u) d = 33u;
    swapT += (float)d / NV_SWAP_MS;
  }
  // Same wait and same curve as drawOver.
  if (swapT <= 0.0f || swapHeld) {
    if ((swapWaited < 10 && txt_refused != swapRefused) || (swapWaits && swapWaited < 18)) {
      swapWaited++; swapHeld = 1; swapT = 0.0f;
      swapRefused = txt_refused;
      txt_boost_next(8);
    } else swapHeld = 0;
  }
  swapWaits = 0;
  if (swapT >= 1.0f) { swapPhase = 0; return; }
  gfx_snap_draw_alpha(anim_smooth(1.0f - swapT));
}

static void drawBehindOfPanel(void *ctx);
static void drawOver(Uint32 now);
static void overStart(int black) {
  overOn = 1; overBlack = black; overEm = 0; overT = 0.0f; overDrawn = 0;
  overWaits = overWaited = 0; overRefused = txt_refused;
  overArea = (GfxRect){ 0, 0, 0, 0 };
  overSheet = 0;
}
void app_snap_black(void) {
  if (anim_policy_reduced) return;
  swapPhase = 0;
  overStart(1);
}
void app_snap_wait(void) { overWaits = swapWaits = 1; }
int  app_snap_active(void) { return overOn; }
void app_snap_hold(void) { if (overOn) overHold = 1; }
int  app_snap_held(void) {
  return (overOn && overT <= 0.0f) || swapPhase == 1 || (swapPhase == 2 && swapT <= 0.0f);
}
int  app_snap_held_whole(void) { return app_snap_held() && (swapPhase || overArea.w <= 0.0f); }
float app_snap_progress(void) { return overOn ? overT : 1.0f; }

int app_snap_screen(void) {
  Uint32 now = SDL_GetTicks();
  if (overKeep) return 1;   // see otherEpisodeStep
  int skip = overSkip;
  overSkip = 0;
  // Two pages opened by the same key (Play on Home opens the title page and the
  // player over it), or a key pressed while the photograph is still whole: it IS
  // what is on the screen. A second one would show a page nobody saw.
  if (!skip && overOn && !overBlack && overT <= 0.0f && !player_is_open() && gfx_snap_ok()) return 1;
  if (skip || anim_policy_reduced || !gfx_snap_ok() || player_is_open() ||
      trailer_is_open() || enteringProfile ||
      screen == SCREEN_LOGIN || screen == SCREEN_CHOICE_PROFILE) { overOn = 0; return 0; }
  // In the middle of another fade the photograph includes it.
  // And the Saved panel keeps its own still background in the same texture.
  int panel = spanel_visible() && !detail_is_open();
  if (!((panel || overOn || swapPhase == 2) && gfx_snap_begin_over())) {
    if (panel) { overOn = 0; return 0; }
    swapPhase = 0; overOn = 0;   // neither may draw from the texture being written
    gfx_snap_begin();
  }
  gfx_no_crop();
  glClearColor(NV_COLOR_BG_R, NV_COLOR_BG_G, NV_COLOR_BG_B, 1.0f);
  glClear(GL_COLOR_BUFFER_BIT);
  gfx_ambient(1.0f);        // the screens let it show through their ramps
  if (panel) { spanel_snapshot(drawBehindOfPanel, &now, now); drawOver(now); }
  else drawBehindOfPanel(&now);
  if (alerts_leaving()) { alerts_photo(now); }   // the list a title was opened from
  stream_sheet_draw(now);   // a source was just picked in it: it fades out too
  gfx_no_crop();
  gfx_snap_finish();
  swapPhase = 0;
  overStart(0);
  return 1;
}

int app_snap_of(void (*draw)(Uint32 now)) {
  Uint32 now = SDL_GetTicks();
  // Always the second texture: the first may be what is about to be drawn.
  if (anim_policy_reduced || !gfx_snap_begin_over()) return 0;
  gfx_no_crop();
  // The same ground as on the screen: the shade of a big picture lets it through.
  glClearColor(NV_COLOR_BG_R, NV_COLOR_BG_G, NV_COLOR_BG_B, 1.0f);
  glClear(GL_COLOR_BUFFER_BIT);
  gfx_ambient(1.0f);
  draw(now);
  drawOver(now);            // one that was still fading out over it
  gfx_no_crop();
  gfx_snap_finish();
  swapPhase = 0;
  overStart(0);
  return 1;
}

int app_snap_area(float x, float y, float w, float h) {
  int whole = app_snap_held();   // the one that is on stays as it is
  // A page that is still coming in covers everything already.
  if (swapPhase) return whole;
  if (!app_snap_screen()) return 0;
  if (!whole) overArea = (GfxRect){ x, y, w, h };
  return 1;
}

int app_snap_sheet(void) {
  return overSheet = app_snap_of(stream_sheet_draw);
}

static void drawOver(Uint32 now) {
  float u;
  Uint32 d;
  if (!overOn) return;
  if (!overBlack && !gfx_snap_ok()) { overOn = 0; return; }
  overDrawn = 1;
  // Frame deltas, capped: see drawSwap.
  d = overEm ? now - overEm : 0u;
  overEm = now ? now : 1u;
  if (d > 33u) d = 33u;
  // THE FADE STARTS WHEN THERE IS SOMETHING UNDER IT. Text is rasterized a few
  // lines per frame and a picture may still be decoding: starting right away
  // showed the new page building itself line by line through the photograph.
  // Nothing moves while it waits, so the text budget can be larger.
  if (overHold) { overHold = 0; overT = 0.0f; d = 0; }
  else if (overT <= 0.0f && overWaited < 300 &&
      (overWaits || (overWaited < 160 && txt_refused != overRefused))) {
    overWaited += (int)d + 1;
    overWaits = 0; overRefused = txt_refused;
    txt_boost_next(8);
    d = 0;
  }
  overWaits = 0;
  overT += (float)d / NV_SWAP_MS;
  if (overT >= 1.0f) { overOn = 0; return; }
  // Slow at both ends: an ease-out starts at full speed, and the first frame
  // then drops a fifth of the old screen at once.
  u = anim_smooth(1.0f - overT);
  if (overBlack) gfx_color((GfxRect){ 0, 0, NV_SCREEN_W, NV_SCREEN_H }, 0.0f, 0, 0, 0, u);
  else {
    if (overArea.w > 0.0f) gfx_crop(overArea.x, overArea.y, overArea.w, overArea.h);
    gfx_snap_draw_alpha(u);
    if (overArea.w > 0.0f) gfx_no_crop();
  }
}

static void drawBehindOfPanel(void *ctx) {
  Uint32 now = *(const Uint32 *)ctx;
  // "See all" fully covers the screen behind (opaque background), so Home
  // doesn't need to be drawn underneath — same reasoning as
  // detail_covers_screen.
  if (!detail_covers_screen() && !see_all_is_open()) {
    drawScreen(screen, now);
    drawSwap(now);
  }
  LAYER_IF(see_all_is_open());
  if (!detail_covers_screen()) see_all_draw(now);
  // With the Saved panel on screen the poster menu is drawn AFTER it
  // (drawScreens): the panel opens it, and underneath it would be under the
  // veil.
  if (!spanel_visible() || detail_is_open()) {
    LAYER_IF(ctx_is_open());
    // The OK watcher is global; the poster menu hint only makes sense when Home
    // has a focused title. In Settings, Schedule and other screens OK belongs
    // to different commands.
    if (ctx_visible() || (screen == SCREEN_HOME && homeReady &&
        home_can_options_title() && !menu_is_open() && !detail_is_open() &&
        !see_all_is_open() && !player_is_open() && !spanel_is_open()))
      ctx_draw(now);
  }
  LAYER_IF(detail_is_open());
  detail_draw(now);
  // The top bar shows on the main screens and hides on the detail page and
  // player, which use the whole screen. It doesn't shift the left content.
  live_tv_closing_draw();
  if (menu_visible() && sidebar_allowed() && !detail_is_open()) {
    // Over live TV it is there with the row of channels, and leaves with it.
    static float bar = 1;
    float before = gfx_opacity_group;
    bar = screen == SCREEN_LIVE ? live_tv_bar() : anim_ramp(bar, 1, .0167f, 200);
    if (menu_is_open()) bar = 1;
    LAYER_IF(menu_is_open());
    gfx_opacity_group = before * bar;
    if (bar > .004f) menu_draw(now);
    gfx_opacity_group = before;
  }
  if (screen == SCREEN_HOME && !detail_is_open()) home_draw_about(now);
  if ((screen == SCREEN_FIND || screen == SCREEN_YOURS) && !detail_is_open()) page_trailer_draw_over();
  // With the Saved panel up it goes over the panel (drawScreens).
  if (!player_is_open() && !overSheet && (!spanel_visible() || detail_is_open())) drawOver(now);
}

static void drawScreens(Uint32 now) {
  static int bgModalSettingsReady;
  static Uint32 modalIsOpenEm;
  int modalSettings = screen == SCREEN_SETTINGS && settings_modal_is_open();
  int modalAddons = screen == SCREEN_ADDONS && addons_ui_modal_is_open();
  if (!modalSettings && !modalAddons) bgModalSettingsReady = 0;
  if (screen == SCREEN_LOGIN)          { login_draw(now);     return; }
  if (screen == SCREEN_CHOICE_PROFILE) { profile_picker_draw(now); return; }
  if (enteringProfile) {
    static const int dx[8] = {0, 26, 36, 26, 0, -26, -36, -26};
    static const int dy[8] = {-36, -26, 0, 26, 36, 26, 0, -26};
    GfxRect bg = {0, 0, NV_SCREEN_W, NV_SCREEN_H};
    int active = (int)((now / 95u) % 8u);
    gfx_color(bg, 0.0f, 0.018f, 0.018f, 0.023f, 1.0f);
    for (int i = 0; i < 8; i++) {
      float alpha = 0.18f + 0.82f * (float)((i - active + 8) % 8) / 7.0f;
      GfxRect point = {NV_SCREEN_W * 0.5f + dx[i] - 8,
                       NV_SCREEN_H * 0.5f + dy[i] - 8, 16, 16};
      gfx_color(point, 0.5f, 1.0f, 1.0f, 1.0f, alpha);
    }
    return;
  }

  // HOME CAN BECOME READY AFTER STARTUP, and until now nobody noticed.
  //
  // homeReady came out of home_start() and was never re-evaluated. In a package
  // WITH prebaked art it starts at 1 and the bug doesn't exist — which is every
  // package this project has built. In a package WITHOUT art (the distributable
  // one, and the Tizen target's, where the .wgt is read-only) it starts at 0,
  // the catalog arrives via sync seconds later, home_update builds the rows —
  // and the app keeps drawing "Preparing your catalog..." forever, with 32 rows
  // ready behind it. MEASURED in the browser: "[home] 32 rows from the catalog"
  // in the log, empty state on screen.
  if (!homeReady && home_has_rows()) {
    homeReady = 1;
    printf("[app] catalog arrived after boot: home released\n");
    fflush(stdout);
  }

  // A real empty state, instead of a black screen that looks like a freeze.
  if (!homeReady && screen == SCREEN_HOME && !player_is_open() && !detail_is_open()) {
    GfxRect bg = { 0, 0, NV_SCREEN_W, NV_SCREEN_H };
    TxtLine t, sb;
    gfx_color(bg, 0.0f, NV_COLOR_BG_R, NV_COLOR_BG_G, NV_COLOR_BG_B, 1.0f);
    if (eyes_quiet()) eyes_waiting(NV_SCREEN_W * 0.5f, 340.0f, 64.0f, 1.0f, 0.3f, 0, now);
    t = txt_line(TXT_TITLE2, "Getting your catalog ready…", 255, 255, 255, 255);
    txt_draw(t, (NV_SCREEN_W - t.w) * 0.5f, 460.0f);
    sb = txt_line(TXT_BODY,
                   sync_state() == SYNC_RUNNING
                     ? "Fetching your add-ons and what you were watching."
                     : "If this does not move on, check your add-ons in your account.",
                   160, 162, 170, 255);
    txt_draw(sb, (NV_SCREEN_W - sb.w) * 0.5f, 546.0f);
    if (menu_visible() && sidebar_allowed()) menu_draw(now);
    return;
  }

  if ((modalSettings || modalAddons) && !player_is_open() && !detail_is_open() && !spanel_visible()) {
    swapPhase = 0; overOn = 0;   // the modal reuses the snapshot FBO
    GfxRect screenWhole = { 0, 0, NV_SCREEN_W, NV_SCREEN_H };
    int canBlur = gfx_snap_ok() && gfx_blur_available(2);
    float entry;
    if (!bgModalSettingsReady) modalIsOpenEm = now;
    if (!bgModalSettingsReady || !canBlur) {
      if (canBlur) {
        gfx_snap_begin();
        gfx_no_crop();
        glClearColor(NV_COLOR_BG_R, NV_COLOR_BG_G, NV_COLOR_BG_B, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
      }
      // The top bar goes into the capture together with Settings. The modal is
      // only drawn after the blur, so it sits above both layers.
      drawBehindOfPanel(&now);
      if (canBlur) {
        gfx_no_crop();
        gfx_snap_finish();
        gfx_blur_generate(2, gfx_snap_texture(), 0.0f);
        bgModalSettingsReady = 1;
      }
    }
    // The background gets 25% of the blur and a slight extra darkening. Both
    // follow the same ramp so the effect doesn't jump on open.
    entry = !canBlur || anim_policy_reduced ? 1.0f :
      anim_smooth((float)(now - modalIsOpenEm) / 280.0f);
    if (canBlur) {
      gfx_snap_draw();
      gfx_blur_draw(2, screenWhole, 0.25f * entry);
    }
    gfx_color(screenWhole, 0.0f, 0.0f, 0.0f, 0.0f, 0.12f * entry);
    LAYER_IF(1);
    if (modalSettings) settings_modal_draw(now);
    else addons_ui_modal_draw(now);
    return;
  }

  // The player covers everything; drawing what's behind it is wasted work — the
  // same reasoning that already applied to the stretched detail card. ...except
  // while the guide preview video GROWS to full screen: then the guide stays
  // around the moving hole (player_draw).
  if (!player_is_open() || player_window_animating(NULL, NULL, NULL, NULL)) {
    // THE SAVED PANEL'S STILL BACKGROUND: with the whole panel on screen,
    // everything behind it is painted ONCE into an FBO, veil included, and
    // later frames only draw the copy and the panel. See spanel_bg in
    // saved_panel.c for the C9 measurement that motivated this.
    //
    // Only with no other layer in between: menu, poster with menu, "See all" and
    // detail change under the panel or need their own drawing, and the guide may
    // have a channel playing in it. The copy is redone when the catalog changes
    // (new rows underneath) and dropped as soon as the panel starts closing.
    { int canStop = screen != SCREEN_GUIDE && screen != SCREEN_LIVE && !live_tv_corner() && !detail_is_open() && !see_all_is_open() &&
                      (!ctx_is_open() || ctx_of_panel()) && !menu_is_open() &&
                      !player_mini_active() && !app_snap_active();
      spanel_bg(canStop, cat_revision(), drawBehindOfPanel, &now); }
    if (screen == SCREEN_SETTINGS && !detail_is_open()) settings_sheet_leaves(now);
    // After the menu: both "Saved" layers darken the whole screen and must sit
    // on top of everything Home drew, including the rail.
    LAYER_IF(spanel_is_open());
    if (spanel_visible() && !detail_is_open()) {
      spanel_draw(now);
      LAYER_IF(ctx_is_open());
      if (ctx_is_open() || spanel_can_options_title()) ctx_draw(now);
      if (!player_is_open() && !overSheet) drawOver(now);
    }
  }
  LAYER_IF(player_is_open());
  player_draw(now);
  if (player_is_open() && !overSheet) drawOver(now);   // the page the play came from, fading out
  // The guide overlay goes ON TOP of the player — the video keeps running
  // behind the 94% background, which says "the TV didn't stop" while changing
  // channels.
  if (guide_overlay_shows()) { if (guide_overlay_is_open()) pointer_layer(); guide_overlay_draw(now); }
  LAYER_IF(episodes_is_open());
  episodes_draw();
  LAYER_IF(stream_sheet_is_open());
  // A just-closed sheet still has a few fade frames. While the source is
  // opening, it must not show over the loading art. If the person opened
  // Sources on purpose, the panel stays usable.
  if (!player_loading() || stream_sheet_is_open()) stream_sheet_draw(now);
  if (overSheet) { drawOver(now); if (!overOn) overSheet = 0; }
  LAYER_IF(tracks_is_open());
  if (!player_loading() || tracks_is_open()) tracks_draw(now);
  LAYER_IF(tracks_time_is_open());
  tracks_time_draw(now);
}

static void app_draw_(Uint32 now);
void app_draw(Uint32 now) {
  app_draw_(now);
  trailer_draw_sound(now);   // speaker cue after a sound toggle
  if (screen == SCREEN_HOME) home_draw_message(now);
  drawFetching(now);
  if (!player_is_open()) undo_draw(now);
  if (!screensaver_covers() && !log_is_open()) nord_down_draw();
  crash_draw(now);
}
static void app_draw_(Uint32 now) {
  // WITH THE LOG PANEL OPEN THE UI IS NOT PAINTED.
  //
  // The panel is an almost full-screen opaque card (alpha 0.94): painting Home
  // under it would be a SECOND full-screen layer, and gfx.c already measured
  // that two of those drop the TV's Mali-G71 to ~40fps. Nothing is lost
  // visually — nothing underneath is visible — and what shows in the 56px frame
  // is the frame's clear color, which main.c already painted.
  //
  // Animations don't stop because of it: they advance in app_update, which
  // keeps running. The video keeps playing too; what it loses is the alpha hole
  // that reveals it, so the video plane stays covered while the panel is up —
  // the desired behaviour for someone who stopped the app to READ the log.
  // THE SCREENSAVER COVERS EVERYTHING: nothing under it is visible, so nothing
  // under it is drawn (same reasoning as the log panel above). With the Home
  // still painted underneath, the TV's GPU spent several full-screen layers per
  // frame and the slow zoom stuttered (Roro, 2026-12-07).
  if (!log_is_open() && screensaver_covers()) { screensaver_draw(now); return; }
  if (!log_is_open() && !(alerts_cover() && !player_is_open())) drawScreens(now);
  if (enteringProfile && !log_is_open()) return;
  // The explainer sits ABOVE any screen (except the log panel, which is a
  // diagnostics tool): it's the first thing the person sees after this update,
  // and nothing may show on top of it.
  player_mini_draw(now);
  live_tv_over(now);
  if (screen == SCREEN_LIVE) { LAYER_IF(live_add_is_open()); live_add_draw(now); }
  LAYER_IF(sintro_is_open());
  if (!log_is_open()) sintro_draw(now);
  LAYER_IF(whatsnew_is_open());
  if (!log_is_open()) whatsnew_draw(now);
  LAYER_IF(whatsnew11_is_open());
  if (!log_is_open()) whatsnew11_draw(now);
  LAYER_IF(whatsnew12_is_open());
  if (!log_is_open()) whatsnew12_draw(now);
  LAYER_IF(whatsnew13_is_open());
  if (!log_is_open()) whatsnew13_draw(now);
  LAYER_IF(whatsnew131_is_open());
  if (!log_is_open()) whatsnew131_draw(now);
  LAYER_IF(whatsnew132_is_open());
  if (!log_is_open()) whatsnew132_draw(now);
  LAYER_IF(whatsnew133_is_open());
  if (!log_is_open()) whatsnew133_draw(now);
  LAYER_IF(whatsnew134_is_open());
  if (!log_is_open()) whatsnew134_draw(now);
  LAYER_IF(whatsnew139_is_open());
  if (!log_is_open()) whatsnew139_draw(now);
  LAYER_IF(whatsnew1312_is_open());
  if (!log_is_open()) whatsnew1312_draw(now);
  LAYER_IF(whatsnew142_is_open());
  if (!log_is_open()) whatsnew142_draw(now);
  LAYER_IF(whatsnew148_is_open());
  if (!log_is_open()) whatsnew148_draw(now);
  LAYER_IF(telemetry_is_open());
  if (!log_is_open()) telemetry_draw(now);
  LAYER_IF(rec_intro_is_open());
  if (!log_is_open()) rec_intro_draw(now);
  LAYER_IF(update_is_open());
  if (!log_is_open()) update_draw(now);
  LAYER_IF(schedule_notice_is_open());
  if (!log_is_open()) schedule_notice_draw(now);
  // The notice center only shows with the person INSIDE the app: on login and
  // the profile picker there's nobody to notify, and the toast's clock only
  // starts on the first frame it can be seen (see notices.c).
  // (profile_picker_done does NOT work as a guard: "Back: continue as X" leaves
  // the picker with `sair`, never with `concluido`, and the center would stay
  // silent.)
  if (!log_is_open() && !player_is_open() && session_logged_in() &&
      screen != SCREEN_LOGIN && screen != SCREEN_CHOICE_PROFILE)
    notices_draw(now);
  // The reminder card sits above the player and the screen: it's a timed
  // notice.
  LAYER_IF(glem_card_is_open());
  if (!log_is_open() && session_logged_in() && screen != SCREEN_LOGIN &&
      screen != SCREEN_CHOICE_PROFILE)
    glem_draw(now);
  LAYER_IF(rec_send_is_open());
  if (!log_is_open()) rec_send_draw(now);
  LAYER_IF(recommend_is_open());
  if (!log_is_open()) recommend_draw(now);
  LAYER_IF(pip_intro_is_open());
  if (!log_is_open()) pip_intro_draw(now);
  LAYER_IF(diagnostics_intro_is_open());
  if (!log_is_open()) diagnostics_intro_draw(now);
  // The screensaver covers everything but the log panel.
  if (!log_is_open()) screensaver_draw(now);
  LAYER_IF(log_is_open());
  log_draw();
}

int app_wants_quit(void) { return quit; }

void app_end(void) {
  undo_flush();
  notices_end();   // clean exit: removes the live session mark
  devmode_end();
  backup_wait();
  if (threadSourceLive) {
    // Shutdown happens after the drawing loop: here we can wait for the
    // transport to close player/AVPlay and the other modules in a safe order.
    // If still RUNNING, invalidate the answer before the join; the worker only
    // writes its own slot. The wait can last ST_DEADLINE_S when the network
    // doesn't answer, and it's a teardown limitation, not a blocking join on
    // the drawing thread during the UI.
    if (atomic_load_explicit(&sourceJob.state, memory_order_acquire) == FJOB_RUNNING) {
      newGenSource();
      clearSourcePending();
      stream_check_stop(1);
    }
    pthread_join(threadSource, NULL);
    threadSourceLive = 0;
    atomic_store_explicit(&sourceJob.state, FJOB_IDLE, memory_order_release);
  }
  waitingSource = 0;
  player_end();
  video_end();    // releases the LS2 name before the process goes away (deploy kills without warning)
  settings_end();
  diagnostics_end();
  library_end();
  explore_end();
  profile_end();
  search_end();
  home_end();
}
