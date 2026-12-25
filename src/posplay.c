#include "posplay.h"
#include "eyes.h"
#include "intro.h"
#include "lang.h"
#include "catalog.h"
#include "extras.h"
#include "gfx.h"
#include "text.h"
#include "tex_cache.h"
#include "layout.h"
#include "anim.h"
#include "settings.h"
#include "detail.h"
#include "discovery.h"
#include "video.h"
#include "player.h"
#include "film_light.h"
#include "schedule.h"
#include "title_facts.h"
#include "reveal.h"
#include "sleep.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Constants from web 1.0.6 (postPlayRecommendationController), not chosen
// here: 90% for a movie, 5 s final countdown.
// Inset for a movie WITHOUT chapters. Proportional, with floor and ceiling: see
// the note in posplay_update. It is recorded that the web uses 90% so it
// doesn't look like the number got lost — 90% of 105 min is ten minutes before
// the end.
#define PP_MOVIE_FRAC     0.045
#define PP_MOVIE_MIN_S    150.0
#define PP_MOVIE_MAX_S    330.0
#define PP_COUNT_S     10
// END-OF-EPISODE REDESIGN (Roro, 2026-12-07: "the player gets minimized and
// there is also a skip credit button, it looks messy"). Modelled on Max and
// Netflix: when a real credits marker starts, the Up Next card counts down
// PP_COUNT_CRED_S and plays the next episode, unless the person picks
// "Watch credits". At the very end of the stream a dismissed card comes back
// once for PP_END_S, the short post-play every service has.
#define PP_COUNT_CRED_S 10
#define PP_END_S           5
// Guards from #115 ("More like this appears too early — at the start of the
// movie"). See posplay_rule_movie.
#define PP_MOVIE_HALF   0.5     // never before half the duration
#define PP_CRED_MIN_FRAC  0.75    // a marker before this is not an end credit
#define PP_DUR_STABLE_S  8.0     // duracao parada ha tanto tempo, no minimo

// Posters of the related titles, at the size of the "Ver tudo" (See all) grid.
#define PP_CARD_W  212.0f
#define PP_CARD_H  318.0f
#define PP_GAP      24.0f
#define PP_MAX       5
// The same row in "film light" (drawRelatedInLight): it fills the width.
#define PP_LIT_MAX   7
#define PP_LIT_W   222.0f
#define PP_LIT_H   333.0f
#define PP_LIT_Y   690.0f
#define PP_LIT_GAP  64.0f        // after the next film of the series, so it stands apart
#define PP_PAD      32.0f
#define PP_LABEL_H 44.0f
// UP NEXT CARD (series). Bottom-right over a full-screen video, like Max,
// Disney+ and Netflix: a 16:9 still, the episode's name, and two buttons.
// The video no longer shrinks for it (only the movie panel still does).
#define PP_EP_W       880.0f
#define PP_EP_THUMB_W 320.0f
#define PP_EP_THUMB_H 180.0f
#define PP_EP_BTN_H    68.0f
#define PP_EP_GAP      26.0f
#define PP_EP_RADIUS    24.0f
// STEP between lines, not gap: txt_block puts line i at y + i*leading.
#define PP_LD_SIN     28.0f

static void colorFocusPosplay(float *r, float *g, float *b) {
  float ar, ag, ab, lum, k = 0.74f;
  settings_accent(&ar, &ag, &ab);
  lum = 0.2126f * ar + 0.7152f * ag + 0.0722f * ab;
  if (lum > 0.88f) k = 0.88f;
  *r = 0.055f + (ar - 0.055f) * k;
  *g = 0.058f + (ag - 0.058f) * k;
  *b = 0.068f + (ab - 0.068f) * k;
}

static int    visible, series2, idx = -1, focus;
// STABLE DURATION. The player passes whatever it has: the metadata's
// duration, the 114 min fallback and, as soon as the pipeline answers, its
// own — and in the first instant the pipeline may report a small, provisional
// duration (the file still arriving — hypothesis of the 10/09 fix, not
// measured here). With a duration of 30 s, the half and the end of the movie
// arrive at 15 s, and the series' 2 min rule applies right away. Deciding only
// after the duration stays STILL for PP_DUR_STABLE_S takes that instant out
// of play without delaying the real end.
static double durView;
static double durStable;

// DISMISSED STICKS. Without this, Back closed the panel and the next frame
// reopened it right away, because the condition to appear (passing 90% of the
// movie) stays true until the end — it was the "can't get out, breaks
// everything" the owner saw. It only applies again when playback LEAVES the
// zone, or when the player opens another title.
static int    dismissed;
static int    question;              // "Still watching?" instead of a countdown
// The eyes ask it (eyes.h): they take the still's place, and when nobody answers
// they fall asleep and the screen goes dark with them. The first key wakes them.
#define PP_SLEEP_MS 60000u
// For the walks and screenshots: NV_STILL_ASK=4000 asks after the first episode and
// falls asleep after that many milliseconds.
static Uint32 hurry(void) { const char *e = getenv("NV_STILL_ASK"); return e ? (Uint32)atoi(e) : 0u; }
static float  askedA, asleepA;       // how much of the question, and of the dark, there is
static int    asleep, saidYes, stirred;
static Uint32 askedAt, driftAt;
static float  anim;
static Uint32 closeEm;              // 0 = no countdown
static int    pedT, pedE, pedTitle = -1;
// Up Next card: focus springs of its two buttons (0 = Next episode,
// 1 = Watch credits), how long the running countdown is (for the fill
// sweep), whether moving to Watch credits stopped it, and whether the
// end-of-stream comeback already happened for this episode.
static float  focusBtn[2];
static Uint32 countMs;
static float  sweepA, sweepAt;     // the countdown's fill: how visible, and how far it got
static int    countStop;
static int    endReopened;
static int    nextT, nextE;          // next episode, when there is one
static char   nextName[120];

int posplay_visible(void) { return visible; }

// A FILM'S POSTERS. The next film of the same series comes first, when there is one; after
// it the related titles, without that film.
static NextFilm next;
static int  hasNext, nextSeen, nRow, row[EX_REL_MAX], askedRow;
static char nextId[32], nextYear[8];

static void gather(void) {
  const CatItem *ci = cat_item(idx);
  int had = hasNext;
  hasNext = ci && title_facts_next(ci->imdb, &next);
  if (hasNext) {
    snprintf(nextId, sizeof nextId, "tmdb:%ld", next.tmdb);
    snprintf(nextYear, sizeof nextYear, "%.4s", next.day);
    nextSeen = cat_history_state_id(nextId, "movie") == 1;
  }
  nRow = 0;
  for (int i = 0; i < extras_n_related() && i < EX_REL_MAX; i++) {
    if (ci && extras_stale(cat_id_source(ci))) break;
    if (hasNext && (!strcmp(extras_related_imdb(i), nextId) ||
                    (!strcmp(extras_related_title(i), next.title) && !strcmp(extras_related_year(i), nextYear)))) continue;
    row[nRow++] = i;
  }
  if (visible && hasNext && !had) focus++;       // it came late: the focus stays on its poster
}
static int nRelated(void) {
  int n = hasNext + nRow, max = player_light() ? PP_LIT_MAX : PP_MAX;
  return n < max ? n : max;
}
static int isNext(int i) { return hasNext && i == 0; }
static const char *rowTitle(int i)  { return isNext(i) ? next.title : extras_related_title(row[i - hasNext]); }
static const char *rowYear(int i)   { return isNext(i) ? nextYear : extras_related_year(row[i - hasNext]); }
static const char *rowPoster(int i) { return isNext(i) ? next.poster : extras_related_poster(row[i - hasNext]); }
static const char *rowId(int i)     { return isNext(i) ? nextId : extras_related_imdb(row[i - hasNext]); }
// What stands over the row while poster `i` is in focus.
static const char *rowLabel(int i, char *d, size_t size) {
  char day[48];
  if (!isNext(i)) return i18n("More like this");
  if (strcmp(next.day, schedule_today()) > 0) {
    desc_data_long(next.day, day, sizeof day);
    snprintf(d, size, i18n("Next in the series, out %s"), day);
    return d;
  }
  return i18n(nextSeen ? "Next in the series, watched" : "Next in the series");
}

// LEAVING THE SCREEN PRESERVING THE CHOICE, and the difference from
// posplay_close is the whole of issue #14.
//
// posplay_close zeroes pedT/pedE/pedTitle, and that is right in its case:
// the player opened another title and the previous one's request no longer
// counts. But the key handlers ARMED the request and called posplay_close on
// the next line, which erased the freshly armed request.
// posplay_asked_episode never returned anything, and the OK on the next
// episode card NEVER worked, on any platform. The id fix from v1.0.10 (app.c,
// the `strcspn` on the composite `ci->imdb`) sits downstream of this gate:
// correct code that never ran, which explains the report that "the 1.0.10 fix
// didn't solve it".
//
// `dispensado` comes along and is not a detail. Without it the condition to
// appear (windowSeries) stays true and the panel comes back on the next frame —
// in the report's video the card doesn't even go away after the OK, which was
// this second defect added to the first.
static void hide(void) { visible = 0; closeEm = 0; focus = 0; dismissed = 1; question = 0; }

void posplay_close(void) {
  visible = 0; closeEm = 0; focus = 0;
  durView = 0.0; durStable = 0.0;   // new title: the duration starts over
  pedT = pedE = 0; pedTitle = -1;
  dismissed = 0;   // new title: the previous one's dismissal no longer counts
  endReopened = 0; countStop = 0; countMs = 0; question = 0;
  askedRow = 0;
}

int posplay_asked_episode(int *t, int *e) {
  if (!pedT) return 0;
  if (t) *t = pedT;
  if (e) *e = pedE;
  pedT = pedE = 0;
  return 1;
}
int posplay_asked_title(void) { int v = pedTitle; pedTitle = -1; return v; }

// Opening ON REQUEST, via the player's button. It exists because dismissing
// started to stick: without a way back, whoever pressed Back once would no
// longer see the related titles on that movie. It clears the dismissal on
// purpose — the explicit request outweighs the earlier refusal.
int posplay_open_related(int idxCatalog) {
  idx = idxCatalog;
  series2 = 0;
  gather();
  if (nRelated() <= 0) return 0;
  focus = 0;
  closeEm = 0;
  dismissed = 0;
  visible = 1;
  return 1;
}

// The episode FOLLOWING the one that is playing, in the single list (already
// sorted by season and episode). Returns 0 when the one playing is the last.
static int findNext(int idxItem, int t, int e) {
  int n = cat_n_episodes(idxItem), i;
  for (i = 0; i < n; i++) {
    const CatEp *ep = cat_episode(idxItem, i);
    if (!ep || ep->season != t || ep->episode2 != e) continue;
    { const CatEp *px = cat_episode(idxItem, i + 1);
      if (!px) return 0;
      nextT = px->season; nextE = px->episode2;
      snprintf(nextName, sizeof nextName, "%s", px->name_str);
      return 1; }
  }
  return 0;
}

// Credits marker that the MOVIE accepts. See posplay_rule_movie.
static int credAccepted(double durSec, double cred) {
  return cred > 1.0 && cred >= durSec * PP_CRED_MIN_FRAC && cred < durSec;
}

// THE MOVIE RULE, stateless (the test calls it directly).
//
// #115, Owlphibia29: "More like this appears too early — at the start of the
// movie". The estimate without a marker no longer came up at second zero (cap
// of half the window, 10/09), but the MARKER passed with no check at all:
// `posSec >= creditos` was enough. And both markers can point to the start of
// the movie:
//   - Matroska chapter: mkv_credits_named matched the FIRST name with
//     "credit", and "Opening Credits" at 90 s is an ordinary chapter in remuxes;
//   - TheIntroDB: third-party data, and intro_credits_sec returned the FIRST
//     credits segment (a movie may have an opening one and the final one).
// With either one, the panel came up at 90 s into the movie. The next episode
// card has had sanity for this since #34 (credWindow, in player.c); the movie
// one never did.
//
// Now, in order:
//   1. NEVER BEFORE HALF of the duration — holds for marker and estimate.
//   2. A marker only counts in the LAST QUARTER (same rule video_credits
//      already uses for the unnamed chapter). Outside it, it is refused and
//      falls back to the estimate, instead of silencing the panel forever.
//   3. An accepted marker rules, and only it (before it, the estimate doesn't
//      come up).
//   4. Without a marker, the usual proportional estimate.
int posplay_rule_movie(double posSec, double durSec, double creditsSec) {
  double window, left2;
  if (durSec <= 1.0) return 0;
  if (posSec < durSec * PP_MOVIE_HALF) return 0;
  if (credAccepted(durSec, creditsSec)) return posSec >= creditsSec;
  // MOVIE WITHOUT CHAPTERS — which is the common case, because MANY sources are
  // MP4 and not Matroska. MEASURED in the TV's log: "mkv: fonte e MP4, sonda
  // dispensada" (source is MP4, probe skipped). Chapters only exist in MKV; in
  // an MP4 there is nothing to read and no marker.
  //
  // Without a marker, all that's left is to estimate, and the estimate is
  // PROPORTIONAL to the duration. Fixing minutes is wrong at both extremes: 3
  // min comes up with the credits already rolling in a long movie (the
  // complaint) and 8 min steals the ending of a short one. Credits tend to be
  // near 4.5% of the movie, with a floor and ceiling for the cases that fall
  // outside the rule.
  window = durSec * PP_MOVIE_FRAC;
  if (window < PP_MOVIE_MIN_S) window = PP_MOVIE_MIN_S;
  if (window > PP_MOVIE_MAX_S) window = PP_MOVIE_MAX_S;
  // THE WINDOW NEVER EXCEEDS HALF THE MOVIE, and this ceiling comes last — on
  // purpose, after the floor, otherwise the floor undoes it.
  //
  // Without it the 150 s floor became the rule on anything shorter than that:
  // `resta` starts out equal to the whole duration, so at second ZERO it was
  // already `resta <= janela` and the panel came up along with the movie.
  if (window > durSec * 0.5) window = durSec * 0.5;
  left2 = durSec - posSec;
  return left2 > 0.0 && left2 <= window;
}

void posplay_update(float dt, Uint32 now, double posSec, double durSec,
                       int ehSeries, int idxCatalog, int windowSeries) {
  int shouldAppear = 0;
  // TWO MARKER SOURCES, in this order and for this reason: the Matroska chapter
  // comes from the very file that is playing, so it describes this copy;
  // TheIntroDB describes the RELEASE, and a copy with a different opening or
  // with an ad in front comes out shifted. When the file speaks, it wins.
  //
  // The second covers the case that previously only had an estimate: a movie in
  // MP4, which has no chapters at all to read.
  double creditsSec = video_credits();
  if (creditsSec <= 1.0) creditsSec = intro_credits_sec();
  anim = anim_spring(anim, visible ? 1.0f : 0.0f, dt, NV_SPRING_SCREEN);
  // The question stays on the panel while it leaves, so nothing changes on the way out.
  if (question) { saidYes = 0; askedA = anim_policy_reduced ? 1.0f : anim_ramp(askedA, 1.0f, dt, 420.0f); }
  else if (visible || anim < 0.02f) askedA = 0.0f;
  if (!question || stirred || !askedAt) askedAt = now ? now : 1u;
  stirred = 0;
  asleep = question && eyes_quiet() && now - askedAt > (hurry() ? hurry() : PP_SLEEP_MS);
  if (asleepA <= 0.0f) driftAt = now;
  asleepA = anim_ramp(asleepA, asleep ? 1.0f : 0.0f, dt, asleep ? 3200.0f : 380.0f);
  // The button turns into the countdown and back in a fade. A full one already looks
  // like the plain button.
  if (closeEm) sweepA = anim_ramp(sweepA, 1.0f, dt, 240.0f);
  else sweepA = sweepAt > 0.98f && !player_light() ? 0.0f : anim_ramp(sweepA, 0.0f, dt, 240.0f);
  focusBtn[0] = anim_spring(focusBtn[0], focus == 0 ? 1.0f : 0.0f, dt, NV_SPRING_FOCUS);
  focusBtn[1] = anim_spring(focusBtn[1], focus == 1 ? 1.0f : 0.0f, dt, NV_SPRING_FOCUS);
  if (durSec - durView > 2.0 || durView - durSec > 2.0) {
    durView = durSec;
    durStable = 0.0;
  } else {
    durStable += dt;
  }
  if (durSec <= 1.0) return;

  if (ehSeries) {
    // THE WINDOW is decided by the player: it is the only one that knows whether
    // the credits started (intro_active/INTRO_CREDITS) beyond the final two
    // minutes. It was the same condition the old "Próximo episódio" box used,
    // and starting to use it here is what allowed deleting that box — there
    // were TWO next episode interfaces on the same screen, one ugly and one new.
    //
    // THE COUNTDOWN is still the web's: only in the final 5 s. Appearing early
    // is useful; starting to count early would take the end of the episode away
    // from the owner.
    shouldAppear = windowSeries && durStable >= PP_DUR_STABLE_S;
  } else {
    // MOVIE: the whole rule lives in posplay_rule_movie, right above, which the
    // test calls without a player or network. Here only the STABLE DURATION
    // enters — see durStable.
    shouldAppear = durStable >= PP_DUR_STABLE_S &&
                   posplay_rule_movie(posSec, durSec, creditsSec);
    // Back from the corner, the related titles may be those of the page that was open.
    if (!askedRow && durStable >= PP_DUR_STABLE_S && !player_mini_film()) {
      const CatItem *ci = cat_item(idxCatalog);
      askedRow = 1;
      if (ci && extras_stale(cat_id_source(ci))) extras_request(cat_id_source(ci), 0, ci->imdbSource[0] ? 0 : ci->tmdb);
    }
    if (shouldAppear || visible) { idx = idxCatalog; gather(); }
  }

  // Left the zone (the owner rewound the movie): the dismissal expires and the
  // panel can come up again when they reach the end once more.
  if (!shouldAppear) dismissed = 0;
  // "Watch credits" lasts until the credits end. When the stream itself ends
  // the card comes back ONCE with a short countdown (Max: "the next episode
  // won't start until the current one is completely finished").
  if (ehSeries && shouldAppear && dismissed && !endReopened && video_finished() &&
      settings_next_auto() && !sleep_end_episode()) {
    dismissed = 0; endReopened = 1;
  }

  if (shouldAppear && !visible && !dismissed) {
    if (!ehSeries)
      printf("[posplay] related at %.0fs of %.0fs (%s)\n", posSec, durSec,
             credAccepted(durSec, creditsSec) ? "credits marker"
             : creditsSec > 1.0 ? "estimate, marker refused"
             : "estimate, no marker");
    idx = idxCatalog;
    series2 = ehSeries;
    focus = 0;
    nextT = nextE = 0; nextName[0] = 0;
    if (series2) {
      int t = 0, e = 0;
      const CatItem *ci = cat_item(idx);
      // WHICH EPISODE IS PLAYING: ask the PLAYER, not the catalog item.
      //
      // MEASURED ON THE TV, and only found because of that: playing Silo S2E8,
      // the panel offered S2E7 and the log confirmed ("automatico (verificado):
      // Silo S02 E07"). The item still pointed to S2E6 — that is how the series
      // came in, through the "Continuar assistindo" (Continue watching) row —
      // and nothing moves it when playback starts via the title page's button.
      // "The next after E6" is E7, and that was literally what the code asked
      // for.
      //
      // The player's epT/epE are the only source that follows the actual
      // playback: player_set_episode writes them on every path that opens
      // an episode. The item remains as a fallback for the case where the
      // player has no episode at all (swapped idx, incomplete data).
      player_episode_current(&t, &e);
      if (!(t > 0 && e > 0) && ci) { t = ci->season; e = ci->episode2; }
      if (t > 0 && e > 0 && findNext(idx, t, e)) {
        closeEm = 0; countMs = 0; countStop = 0;
        focusBtn[0] = 1.0f; focusBtn[1] = 0.0f;
        visible = 1;
        // A REAL CREDITS MARKER (windowSeries 2): the credits are rolling, so
        // the countdown starts now, like Max and Netflix. The 2-minute
        // estimate (1) may still be the last scene: there it waits for the
        // final seconds, as before.
        if (windowSeries == 2 && settings_next_auto() && !question) {
          double left2 = durSec - posSec;
          if (left2 > (double)PP_COUNT_CRED_S) left2 = PP_COUNT_CRED_S;
          if (left2 < 1.0) left2 = 1.0;
          countMs = (Uint32)(left2 * 1000.0);
          closeEm = now + countMs;
          if (!closeEm) closeEm = 1;
        }
      }
      // No next episode (end of the series): nothing appears. Showing an empty
      // panel on the last episode would be worse than showing nothing.
    } else if (nRelated() > 0) {
      closeEm = 0;              // a movie has no countdown: the owner chooses
      visible = 1;
    }
  }

  // FINAL COUNTDOWN, the 5 s that posplay.h documents
  // (the web's POST_PLAY_RECOMMENDATION_FINAL_COUNTDOWN_SECONDS). The header
  // "A seguir em %d s" (Next in %d s), the PP_COUNT_S constant and the block
  // right below that consumes `closeEm` had been here since this file's first
  // commit; the only line that ARMS the clock was missing. The panel stayed on
  // "A seguir" forever and nothing played by itself — in issue #14's video that
  // is what you see.
  //
  // AFTER the block that opens the panel, and not before: in the frame where
  // the panel comes up, `visivel` only becomes 1 up there. Arming before would
  // leave the first frame out, and if it is already one of the final seconds the
  // clock never arms — that is how this test failed the first time.
  //
  // It counts what REALLY remains, not 5 s from now: the credits start well
  // before the end in some series, and a fixed clock would fire in the middle
  // of them.
  // Autoplay off (Settings > Playback): no countdown; the player leaves at the end.
  if (visible && series2 && !closeEm && !question && !countStop &&
      settings_next_auto()) {
    double left2 = durSec - posSec;
    // THE STREAM ENDED (Roro, 1.5.35: "when an episode ended nothing happened,
    // it was stuck on the player"). The duration the pipeline reports can be a
    // few seconds longer than the stream, so the position stops short of the
    // last 5 s and the countdown never armed. End of stream is the end.
    // The short post-play: the card stays PP_END_S on the ended stream.
    if (video_finished()) left2 = PP_END_S;
    if (left2 <= (double)PP_COUNT_S) {
      if (left2 < 0.0) left2 = 0.0;
      countMs = (Uint32)(left2 * 1000.0);
      closeEm = now + countMs;
      if (!closeEm) closeEm = 1;   // 0 means "no countdown"
    }
  }

  // The countdown only applies to the next episode.
  //
  // Two things can stop it (sleep.c): the sleep timer set to "End of episode",
  // which ends the night here, and SLEEP_AUTO_MAX episodes in a row with no key
  // pressed, which turns the panel into "Still watching?" and waits for OK.
  if (visible && closeEm && now >= closeEm) {
    if (sleep_end_episode()) {
      sleep_disable();
      hide();
      player_toast(i18n("Sleep timer: the next episode won't start"), 8000);
    } else if (sleep_ask() || hurry()) {
      closeEm = 0;
      question = 1;
    } else {
      pedT = nextT; pedE = nextE;
      sleep_auto_advanced();
      hide();
    }
  }
}

int posplay_event(const SDL_Event *e) {
  int k;
  if (!visible || e->type != SDL_KEYDOWN) return 0;
  k = e->key.keysym.sym;
  stirred = 1;
  if (asleep) return 1;
  if (k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE ||
      e->key.keysym.scancode == NV_SCANCODE_BACK) {
    // Dismissing CANCELS the countdown and lets the video finish in peace. And it
    // STICKS: closing without marking made the panel come back on the next
    // frame. And it is hiding, not posplay_close, precisely because the mark
    // has to survive — the "close; mark again" pair that was here was the same
    // trip-up that erased the OK's request right below.
    hide();
    return 1;
  }
  // DOWN takes the panel out of the way AND gives the controls back. The owner's
  // request: with the panel on air he wants to be able to go down to the time
  // bar without losing playback. Back only dismisses; DOWN dismisses and shows
  // the player.
  if (k == SDLK_DOWN) {
    hide();
    return 2;
  }
  if (series2) {
    // Two buttons: Next episode (0) and Watch credits (1). Moving to Watch
    // credits stops the countdown: someone choosing is not rushed.
    if (k == SDLK_RIGHT || k == SDLK_LEFT) {
      int new_one = k == SDLK_RIGHT ? 1 : 0;
      if (new_one != focus) {
        focus = new_one;
        if (focus == 1 && closeEm) { closeEm = 0; countStop = 1; }
      }
      return 1;
    }
    if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
      if (focus == 0) { pedT = nextT; pedE = nextE; saidYes = 1; }
      hide();
      return 1;
    }
    if (k == SDLK_UP) return 1;
    return 0;
  }
  { int n = nRelated();
    if (k == SDLK_RIGHT && focus + 1 < n) { focus++; return 1; }
    if (k == SDLK_LEFT  && focus > 0)     { focus--; return 1; }
    if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
      const char *id = rowId(focus);
      int target = id[0] ? cat_index_by_imdb(id) : -1;
      if (target >= 0) { pedTitle = target; hide(); }
      // NOT IN THE LOCAL CATALOG, which is the NORMAL case: the related title comes
      // from Trakt and the catalog has the titles of the home rows. Before, OK
      // simply did nothing — the report's "can't click". desc_request_title is
      // the same path the title page already uses (detail.c:938) to open a
      // related title that we don't have yet.
      else if (!strncmp(id, "tmdb:", 5)) { desc_request_title_tmdb(atol(id + 5), "movie"); hide(); }
      else if (id[0]) { desc_request_title(id); hide(); }
      return 1;
    } }
  return 0;
}

// THE NEXT EPISODE IN "FILM LIGHT" (Settings > Playback > Player controls): its picture
// in the bottom right corner with a frame in the film's color, and the countdown running
// through the button. The same keys and the same tired eyes as the card below.
// Small, and with no shade over the film: the credits are still being read (Roro, 2026-12-25).
#define PP_NEXT_W     540.0f
#define PP_NEXT_H     304.0f
#define PP_NEXT_Y     612.0f
#define PP_NEXT_ROUND  24.0f
#define PP_NEXT_PAD    28.0f
#define PP_NEXT_BTN_H  72.0f
#define PP_NEXT_BTN_GAP 14.0f
static void drawNextInLight(Uint32 now, float a) {
  static RevealArt art;
  static char artOf[512];
  const float *lit = film_light(FILM_LIT);
  const CatItem *ci = cat_item(idx);
  const CatEp *px = NULL;
  float x = NV_SCREEN_W - 96.0f - PP_NEXT_W + (1.0f - a) * 120.0f, radius = PP_NEXT_ROUND / PP_NEXT_H, in;
  const float textW = PP_NEXT_W - 2 * PP_NEXT_PAD;
  float eyes = eyes_quiet() ? anim_smooth(askedA) : 0.0f;
  GfxRect card = { x, PP_NEXT_Y, PP_NEXT_W, PP_NEXT_H };
  const char *pic;
  char em[96], name[160];
  GLuint t;
  TxtLine l;
  a = anim_clamp(a, 0, 1);
  if (a < .99f) txt_boost(10);
  for (int i = 0; i < cat_n_episodes(idx); i++) {
    const CatEp *e = cat_episode(idx, i);
    if (e && e->season == nextT && e->episode2 == nextE) { px = e; break; }
  }
  film_glow(card, PP_NEXT_ROUND, 60, .5f * a);
  gfx_color((GfxRect){ card.x - 4, card.y - 4, card.w + 8, card.h + 8 }, (PP_NEXT_ROUND + 4) / (PP_NEXT_H + 8), lit[0], lit[1], lit[2], a);
  pic = px && px->thumb[0] && !tex_failed(px->thumb) ? px->thumb : ci ? ci->backdrop : "";
  if (strcmp(pic, artOf)) { snprintf(artOf, sizeof artOf, "%s", pic); memset(&art, 0, sizeof art); }
  t = pic[0] ? tex_get_larg(pic, card.w) : 0;
  in = reveal_art(&art, t != 0, now);
  gfx_color(card, radius, .08f, .08f, .09f, a);
  if (t) {
    gfx_tex_aspect_current = tex_aspect(pic); gfx_card_force_cover_current = 1;
    gfx_rect(card, t, GFX_CARD, 0, 0, 0, radius, 1.25f, 1.25f, 1.25f, a * in);
    gfx_tex_aspect_current = 0; gfx_card_force_cover_current = 0;
  }
  if (eyes > 0) gfx_color(card, radius, 0, 0, 0, a * eyes);
  { const float *deep = film_light(FILM_DEEP);
    gfx_rect(card, 0, GFX_VEIL_CARD, 1, 0, 0, radius, deep[0], deep[1], deep[2], a * (1 - eyes)); }

  if (px && px->name_str[0]) {
    snprintf(em, sizeof em, i18n("Next, episode %d"), nextE);
    snprintf(name, sizeof name, "%s", px->name_str);
  } else {
    snprintf(em, sizeof em, "%s", i18n("Up next"));
    snprintf(name, sizeof name, i18n("Episode %d"), nextE);
  }
  { float tx = x + PP_NEXT_PAD, base = card.y + card.h;
    film_ink_on(film_line(TXT_DK_LABEL, em, textW), tx, base - 104, 38, lit, a * (1 - askedA));
    if (askedA > 0) film_ink_on(film_line(TXT_DK_LABEL, i18n("Still watching?"), textW), tx, base - 104, 38, lit, a * askedA);
    // A long name gets smaller letters before it gets cut.
    l = film_line(TXT_DK_TITLE, name, 0);
    if (l.w > textW) l = film_line(TXT_DK_CARD, name, textW);
    film_ink_on(l, tx, base - 52, 54, FILM_WHITE, a);
    if (px) film_ink_on(film_line(TXT_DK_SUB, px->duration[0] ? px->duration : px->data, textW), tx, base - 16, 36, FILM_WHITE, a * .92f); }

  { const char *label[2] = { "Next episode", "Watch credits" };
    // Together as wide as the card; longer words (Portuguese) reach out to its left.
    float words = (float)film_line(TXT_DK_LABEL, i18n(label[0]), 420).w + (float)film_line(TXT_DK_LABEL, i18n(label[1]), 420).w;
    float side = fmaxf(26.0f, (PP_NEXT_W - PP_NEXT_BTN_GAP - words) / 4);
    float bx = x + PP_NEXT_W - words - 4 * side - PP_NEXT_BTN_GAP;
    for (int b = 0; b < 2; b++) {
      float f = anim_clamp(focusBtn[b], 0, 1), ink[3];
      GfxRect r = { bx, PP_NEXT_Y + PP_NEXT_H + 20, 0, PP_NEXT_BTN_H };
      l = film_line(TXT_DK_LABEL, i18n(label[b]), 420);
      r.w = l.w + 2 * side;
      if (f > .01f) film_glow(r, PP_NEXT_BTN_H / 2, 44, .7f * f * a);
      gfx_color(r, .5f, .04f, .04f, .047f, .80f * (1 - f) * a);
      gfx_color(r, .5f, lit[0], lit[1], lit[2], f * a);
      if (b == 0 && closeEm && countMs) {
        sweepAt = anim_clamp(1.0f - (float)(closeEm > now ? closeEm - now : 0) / (float)countMs, 0, 1);
      }
      if (b == 0 && sweepA > 0 && sweepAt > 0) {
        gfx_crop(r.x, r.y, r.w * sweepAt, r.h);
        gfx_color(r, .5f, 0, 0, 0, .22f * sweepA * f * a);
        gfx_no_crop();
      }
      for (int i = 0; i < 3; i++) ink[i] = anim_mix(FILM_WHITE[i], FILM_INK[i], f);
      film_ink(l, r.x + side, r.y + (PP_NEXT_BTN_H - l.h) * .5f, ink, a);
      bx += r.w + PP_NEXT_BTN_GAP;
    } }

  // As on the other card: the dark comes over everything and the eyes drift in it.
  if (eyes > 0) {
    float s = anim_smooth(asleepA), sec = (float)((now - driftAt) % 600000u) / 1000.0f;
    float mx = NV_SCREEN_W * .5f + 160.0f * sinf(sec * .0209f), my = NV_SCREEN_H * .5f + 90.0f * sinf(sec * .0314f);
    float ex = card.x + card.w * .5f, ey = card.y + 96.0f;
    if (asleepA > 0) gfx_color((GfxRect){ 0, 0, NV_SCREEN_W, NV_SCREEN_H }, 0, 0, 0, 0, s * a);
    eyes_tired(ex + (mx - ex) * s, ey + (my - ey) * s, 54.0f + 8.0f * s, a * eyes * (1.0f - .45f * s),
               asleep ? 1.0f : 0.0f, saidYes && !visible, now);
  }
}

// "MORE LIKE THIS" AFTER A FILM, in the same light: posters across the screen, and over
// them in large letters the name of the one in focus.
static void drawRelatedInLight(Uint32 now, float a) {
  static RevealArt art[PP_LIT_MAX];
  static RevealFocus foc[PP_LIT_MAX];
  const float *lit = film_light(FILM_LIT);
  float y = PP_LIT_Y + (1.0f - a) * 60.0f, f[PP_LIT_MAX], step;
  int n = nRelated();
  a = anim_clamp(a, 0, 1);
  if (a < .99f) txt_boost(10);
  step = hasNext ? (NV_SCREEN_W - 2 * 96.0f - 2 * PP_LIT_W - PP_LIT_GAP) / (PP_LIT_MAX - 2)
                 : (NV_SCREEN_W - 2 * 96.0f - PP_LIT_W) / (PP_LIT_MAX - 1);
  gfx_rect((GfxRect){ 0, 200, NV_SCREEN_W, NV_SCREEN_H - 200 }, 0, GFX_FILM_VEIL, .86f, 1, 0, 0, 0, 0, 0, a);
  for (int i = 0; i < n; i++) {
    TxtLine name = film_name(rowTitle(i), 1500);
    f[i] = reveal_focus(&foc[i], i == focus, now);
    // The names change places under a fade that never shows two at full strength.
    { float k = a * anim_smooth(anim_clamp(f[i] * 2 - 1, 0, 1));
      // In smaller letters it shares the year's line.
      if (name.h < film_line(TXT_DK_NAME, "A", 0).h) film_ink_on(name, 96, y - 34, 70, FILM_WHITE, k);
      else film_ink_on(name, 96, y - 30, 92, FILM_WHITE, k);
      film_ink_on(film_line(TXT_DK_TITLE, rowYear(i), 0), 96 + name.w + 24, y - 34, 70, lit, k); }
  }
  // Over the name what it is, changing the same way.
  { char s[96];
    float k = hasNext ? f[0] : 0;
    film_ink_on(film_line(TXT_DK_TEXT, i18n("More like this"), 0), 96, y - 126, 48, lit, a * anim_smooth(anim_clamp(1 - k * 2, 0, 1)));
    if (k > .5f) film_ink_on(film_line(TXT_DK_TEXT, rowLabel(0, s, sizeof s), 0), 96, y - 126, 48, lit, a * anim_smooth(k * 2 - 1)); }
  // The poster in focus goes last, over its neighbors.
  for (int pass = 0; pass < 2; pass++)
    for (int i = 0; i < n; i++) {
      float s = 1 + .06f * f[i], in, k = (1.0f - .3f * (1 - f[i])) * 1.25f;
      float x = hasNext && i ? 96 + PP_LIT_W + PP_LIT_GAP + (i - 1) * step : 96 + i * step;
      GfxRect r = { x - PP_LIT_W * (s - 1) * .5f, y - PP_LIT_H * (s - 1) * .5f, PP_LIT_W * s, PP_LIT_H * s };
      const char *po = rowPoster(i);
      GLuint t;
      if ((i == focus) != pass) continue;
      t = po[0] ? tex_get_larg(po, PP_LIT_W) : 0;
      in = reveal_art(&art[i], t != 0, now);
      if (f[i] > .01f) film_glow(r, 20, 70, .75f * f[i] * a);
      if (in < 1 || !t) film_card(r, 20, 1.0f - .3f * (1 - f[i]), a);
      if (t) {
        gfx_tex_aspect_current = tex_aspect(po); gfx_card_force_cover_current = 1;
        gfx_rect(r, t, GFX_CARD, 0, 0, 0, 20 / r.h, k, k, k, a * in);
        gfx_tex_aspect_current = 0; gfx_card_force_cover_current = 0;
      } else if (!po[0] || tex_failed(po))
        film_initials(rowTitle(i), r.x + r.w * .5f, r.y + r.h * .45f, .5f * s, a);
      film_frame(r, 20, f[i], a);
    }
}

void posplay_draw(Uint32 now, float baseY) {
  float a = anim, x = NV_DETP_X;
  if (a < 0.01f) return;
  if (!series2 && player_light()) { drawRelatedInLight(now, a); return; }
  if (series2 && player_light()) { drawNextInLight(now, a); return; }

  if (series2) {
    // UP NEXT CARD, bottom-right, over the full-screen video (Roro,
    // 2026-12-07: the shrinking player plus a separate Skip credits pill
    // looked messy). Same anatomy as Max / Disney+ / Netflix: a soft scrim in
    // the corner, a 16:9 still, "Up next" + the episode, and two buttons. The
    // countdown is a fill that sweeps across the focused Next episode button.
    const CatItem *ci = cat_item(idx);
    const CatEp *px = NULL;
    int i, n = cat_n_episodes(idx);
    float w = PP_EP_W;
    float xr = NV_SCREEN_W - NV_DETP_X;
    float x0 = xr - w;
    float hTot = PP_EP_THUMB_H + PP_EP_GAP + PP_EP_BTN_H;
    float up = (1.0f - a) * 28.0f;
    float y0 = baseY - hTot + up;
    float prog = 0.0f;
    char cab[96], num[40];
    GfxRect tr;

    for (i = 0; i < n; i++) {
      const CatEp *e = cat_episode(idx, i);
      if (e && e->season == nextT && e->episode2 == nextE) { px = e; break; }
    }
    if (closeEm && countMs) {
      Uint32 missing = closeEm > now ? closeEm - now : 0;
      prog = 1.0f - (float)missing / (float)countMs;
      if (prog < 0.0f) prog = 0.0f;
      if (prog > 1.0f) prog = 1.0f;
      sweepAt = prog;
    }

    // SCRIM: a bottom veil (the same one the Audio and subtitles sheet
    // uses), so the text reads over a bright credits frame without a hard box
    // over the picture.
    { float vy = y0 - 300.0f, vs = y0 - 40.0f;
      gfx_rect((GfxRect){ 0, vy, NV_SCREEN_W, vs - vy }, 0, GFX_VEIL_LOW,
               0, 0, 0, 0.0f, 0, 0, 0, 0.62f * a);
      gfx_color((GfxRect){ 0, vs, NV_SCREEN_W, NV_SCREEN_H - vs }, 0.0f, 0, 0, 0, 0.62f * a);
      gfx_rect((GfxRect){ 0, vs, NV_SCREEN_W, NV_SCREEN_H - vs }, 0, GFX_VEIL_LOW,
               0, 0, 0, 0.0f, 0, 0, 0, 0.30f * a); }

    float eyes = eyes_quiet() ? anim_smooth(askedA) : 0.0f;
    // STILL, 16:9, with the episode number on it.
    tr.x = x0; tr.y = y0; tr.w = PP_EP_THUMB_W; tr.h = PP_EP_THUMB_H;
    { const char *art_img = (px && px->thumb[0]) ? px->thumb
                       : (ci ? ci->backdrop : "");
      GLuint t = art_img[0] ? tex_get_larg(art_img, tr.w) : 0;
      float radius = 14.0f / tr.h;
      gfx_color(tr, radius, .16f, .16f, .17f, a);
      if (t) {
        gfx_tex_aspect_current = tex_aspect(art_img);
        gfx_rect(tr, t, GFX_CARD, 0, 0, 0, radius, 0, 0, 0, a);
        gfx_tex_aspect_current = 0.0f;
      }
      gfx_ring(tr, radius, 1.5f, 1.0f, 1.0f, 1.0f, 0.14f * a);
      if (eyes > 0.0f) gfx_color(tr, radius, 0.0f, 0.0f, 0.0f, a * eyes); }

    // TEXT beside the still: "Up next · S2E8", name, date · runtime, synopsis.
    { float tx = tr.x + tr.w + 28.0f;
      float tw = xr - tx;
      float ty = y0 + 2.0f;
      TxtLine t;
      snprintf(num, sizeof num, i18n("S%dE%d"), nextT, nextE);
      snprintf(cab, sizeof cab, "%s  ·  %s", i18n("Up next"), num);
      t = txt_line_cut(TXT_DET_META2, cab, 222, 224, 230, 255, tw);
      txt_draw_alpha(t, tx, ty, a * (1.0f - askedA));
      if (askedA > 0.0f)
        txt_draw_alpha(txt_line_cut(TXT_DET_META2, i18n("Still watching?"), 222, 224, 230, 255, tw), tx, ty, a * askedA);
      ty += t.h + 6.0f;
      t = txt_line_cut(TXT_HEADLINE, (px && px->name_str[0]) ? px->name_str : num,
                          255, 255, 255, 255, tw);
      txt_draw_alpha(t, tx, ty, a);
      ty += t.h + 8.0f;
      if (px && (px->data[0] || px->duration[0])) {
        char est[96];
        snprintf(est, sizeof est, "%s%s%s", px->duration,
                 px->data[0] && px->duration[0] ? "  ·  " : "", px->data);
        { TxtLine l = txt_line_cut(TXT_PG_END, est, 176, 179, 186, 255, tw);
          txt_draw_alpha(l, tx, ty, a * 0.95f);
          ty += l.h + 8.0f; } }
      if (px && px->synopsis[0] && ty + PP_LD_SIN * 2.0f <= y0 + PP_EP_THUMB_H + 6.0f)
        txt_block(TXT_PG_END, px->synopsis, 176, 179, 186, tx, ty, tw,
                  PP_LD_SIN, a * 0.85f, 2); }

    // BUTTONS. White when focused (the player's focus), dark glass when not.
    // Label rasters are cached in both inks and crossfaded by the focus spring.
    { const char *rot[2] = { "Next episode", "Watch credits" };
      float bx = x0, by = y0 + PP_EP_THUMB_H + PP_EP_GAP, h = PP_EP_BTN_H;
      int b;
      for (b = 0; b < 2; b++) {
        float f = focusBtn[b];
        int icon = (b == 0);
        TxtLine bright = txt_line(TXT_BODY, rot[b], 250, 250, 252, 255);
        TxtLine dark = txt_line(TXT_BODY, rot[b], 18, 18, 20, 255);
        float side = 30.0f, ic = icon ? 30.0f : 0.0f, ig = icon ? 14.0f : 0.0f;
        float bw = bright.w + side * 2.0f + ic + ig;
        GfxRect r = { bx, by, bw, h };
        float radius = 0.5f;
        float lx = bx + side + ic + ig, ly = by + (h - bright.h) * 0.5f;
        GfxRect ri = { bx + side, by + (h - ic) * 0.5f, ic, ic };
        float sw = b == 0 ? sweepA : 0.0f;
        if (b == 0 && bw < 300.0f) {
          float slack = (300.0f - bw) * 0.5f;
          bw = 300.0f; r.w = bw; lx += slack; ri.x += slack;
        }
        // Focus glow, then the surface.
        if (f > 0.01f) {
          GfxRect light = { r.x - h * 0.7f, r.y - h * 0.7f, r.w + h * 1.4f, r.h + h * 1.4f };
          gfx_rect(light, 0, GFX_SHADOW, 1.0f, 0, 0, 0.5f, 1.0f, 1.0f, 1.0f, 0.12f * f * a);
        }
        gfx_color(r, radius, .12f, .12f, .13f, .82f * a);
        gfx_color(r, radius, 0.97f, 0.97f, 0.97f, f * (1.0f - sw) * a);
        // COUNTDOWN SWEEP: a lighter track, the solid white fill growing left to
        // right, and the dark label only where the fill is.
        if (sw > 0.0f) gfx_color(r, radius, 1.0f, 1.0f, 1.0f, 0.22f * f * sw * a);
        { float d = f * (1.0f - sw), k = 1.0f - d * 0.93f;
          txt_draw_alpha(bright, lx, ly, (1.0f - d) * a);
          txt_draw_alpha(dark, lx, ly, d * a);
          if (icon) gfx_icon(ri, "play", k, k, k + d * 0.01f, a); }
        if (sw > 0.0f && sweepAt > 0.0f) {
          gfx_crop(r.x, r.y, r.w * sweepAt, r.h);
          gfx_color(r, radius, 0.97f, 0.97f, 0.97f, sw * a);
          txt_draw_alpha(dark, lx, ly, sw * a);
          if (icon) gfx_icon(ri, "play", .07f, .07f, .08f, sw * a);
          gfx_no_crop();
        }
        bx += bw + 18.0f;
      } }

    // The dark comes over everything, and the eyes go to the middle of it. There
    // they drift, very slowly: nothing may stand still on an OLED all night.
    if (eyes > 0.0f) {
      float s = anim_smooth(asleepA), t = (float)((now - driftAt) % 600000u) / 1000.0f;
      float mx = NV_SCREEN_W * 0.5f + 160.0f * sinf(t * 0.0209f), my = NV_SCREEN_H * 0.5f + 90.0f * sinf(t * 0.0314f);
      float ex = tr.x + tr.w * 0.5f, ey = tr.y + tr.h * 0.5f;
      if (asleepA > 0.0f) gfx_color((GfxRect){ 0, 0, NV_SCREEN_W, NV_SCREEN_H }, 0.0f, 0, 0, 0, s * a);
      eyes_tired(ex + (mx - ex) * s, ey + (my - ey) * s, 62.0f, a * eyes * (1.0f - 0.45f * s),
                 asleep ? 1.0f : 0.0f, saidYes && !visible, now);
    }
    return;
  }

  // MOVIE: the related titles that Trakt already gave when the title opened.
  { int n = nRelated(), i;
    float y, up = (1.0f - a) * 20.0f;
    char label[96];
    TxtLine cab;
    cab = txt_line(TXT_ROW_TITLE, rowLabel(focus, label, sizeof label), 255, 255, 255, 255);
    y = baseY - PP_CARD_H - PP_LABEL_H - (float)cab.h - 18.0f + up;

    // OWN BACKGROUND. The footer gradient is strong only at the base, and this row
    // lives above it: over a bright scene the posters and names vanished. A
    // panel with its own fill doesn't depend on what is behind it — same
    // decision as the pause panel.
    { GfxRect bg = { x - PP_PAD, y - PP_PAD,
                        NV_SCREEN_W - (x - PP_PAD) * 2.0f,
                        (float)cab.h + 18.0f + PP_CARD_H + PP_LABEL_H + PP_PAD * 2.0f };
      gfx_color(bg, PP_EP_RADIUS / bg.h, .04f, .04f, .05f, 0.86f * a); }

    txt_draw_alpha(cab, x, y, a);
    y += (float)cab.h + 18.0f;
    for (i = 0; i < n; i++) {
      float cx = x + (float)i * (PP_CARD_W + PP_GAP);
      const char *po = rowPoster(i);
      GLuint t = po[0] ? tex_get_larg(po, PP_CARD_W) : 0;
      float radius = settings_radius_poster_px() / PP_CARD_W;
      int sel = (i == focus);
      GfxRect r = { cx, y, PP_CARD_W, PP_CARD_H };
      if (sel) {
        float fr, fg, fb;
        GfxRect ring = { cx - 4, y - 4, PP_CARD_W + 8, PP_CARD_H + 8 };
        colorFocusPosplay(&fr, &fg, &fb);
        gfx_color(ring, settings_radius_poster_px() / (PP_CARD_W + 8.0f), fr, fg, fb, a);
      }
      if (t) {
        gfx_tex_aspect_current = tex_aspect(po);
        gfx_rect(r, t, GFX_CARD, sel ? 1.0f : 0.0f, 0, 0, radius, 0, 0, 0, a);
        gfx_tex_aspect_current = 0.0f;
      } else {
        // DARK, and the same 0.133 that the title page uses for the poster that
        // hasn't arrived yet. The light skeleton that was here became a WHITE
        // block in the middle of the scene — the owner photographed five of them.
        gfx_color(r, radius, .133f, .133f, .133f, a);
      }
      { int c = sel ? 255 : 214;
        TxtLine l = txt_line_cut(TXT_DET_META2, rowTitle(i),
                                     c, c, c, 255, PP_CARD_W);
        txt_draw_alpha(l, cx, y + PP_CARD_H + 10.0f, a * (sel ? 1.0f : 0.86f)); }
    }
    { TxtLine t = txt_line(TXT_DET_META2,
                             "OK to open  ·  Down for the player  ·  Back to dismiss",
                             150, 154, 163, 255);
      txt_draw_alpha(t, x, y + PP_CARD_H + PP_LABEL_H - 4.0f, a * 0.85f); } }
}
