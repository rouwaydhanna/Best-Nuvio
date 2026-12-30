// Playback screen, in the format of OUR WEB APP.
//
// The reference changed: this legacy variant follows the web app's player (the
// #playerUiRoot block in css/components.css), not the Apple TV app's that the
// nuvio-native prototype draws. What came from there is the MECHANICS — focus
// spring, auto-hide, pipeline hole — because that part isn't a matter of style.
// The arrangement and measures are the web's, noted one by one below.
//
// webOS Enhanced separates the playback actions into pills in the bottom left
// corner and the quick actions in the right corner above the bar. Elapsed and
// remaining time sit below the bar, and the title logo replaces the text when
// already loaded.
//
// These are three behaviours observed on the device, and each changes the whole
// drawing:
//
// 1. While playing, the screen is ONLY the frame. Zero interface. No
// residual bar, no corner clock — what appears over the image
// when nobody asked is noise.
// 2. Any direction on the D-pad RAISES the controls from the bottom. They don't
//   blink
// in: they come in with a spring, sliding from below, along with the veil.
// 3. Still for a few seconds, they disappear by themselves — but not while the
//   video
// is paused. Paused without controls the user stares at a
// frozen frame without knowing what happened.
#include "player.h"
#include "recap.h"
#include "stall_watch.h"
#include "eyes.h"
#include "reveal.h"
#include "osdbhash.h"
#include "sleep.h"
#include "data.h"
#include "progress.h"
#include "profiles.h"
#include "trailer.h"
#include "langs.h"
#include "orig_lang.h"
#include "lang.h"
#include "posplay.h"
#include "extras.h"
#include "video.h"
#include "addons.h"
#if defined(NV_MAC_VIDEO)
#include "video_mac.h"
#endif
#include "tracks.h"
#include "gfx.h"
#include "text.h"
#include "tex_cache.h"
#include "anim.h"
#include "layout.h"
#include "detail.h"
#include "catalog.h"
#include "series_alias.h"
#include "hero_art.h"
#include "live_color.h"

// THE TIZEN SHELL NEEDS TO KNOW IF THE PLAYER IS ON SCREEN.
// tools/tizen-shell.html translates the Samsung remote's media keys (play/pause,
// stop, forward, rewind) into the keys this file already understands — and can
// only do that while the player exists. Outside it, play/pause would become "OK"
// on whatever was focused, including a menu item that marks something as watched.
// A stray OK already did exactly that once on the owner's account (#36). The
// notice is given on the THREE transitions of `aberto`, and only on them: nothing
// per frame.
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
static void notifyShellIsOpen(int v) { EM_ASM({ window.nvPlayerIsOpen = $0; }, v); }
#else
static void notifyShellIsOpen(int v) { (void)v; }
#endif
#include "trakt.h"
#include "sync.h"
#include "parental.h"
#include "episodes.h"
#include "streams.h"
#include "source_filter.h"
#include "source_notice.h"
#include "home_release.h"
#include "badges.h"
#include "subtitle.h"
#include "ass_render.h"
#include "subtitle_engine.h"
#include "imgsub.h"
#include "guests.h"
#include "title_facts.h"
#include "person.h"
#include "intro.h"
#include "seekr.h"
#include "queue.h"
#include "seekr_view.h"
#include "scene_cast.h"
#include "known_from.h"
#include "watched.h"     /* end of episode/movie for Simkl and the account */
#include "watched_ep.h"   /* the "watched" check in the episode list (issue #100) */
#include "pause_screen.h"
#include "home.h"
#include "discovery.h"
#include "app.h"
#include "guide.h"
#include "epg.h"
#include "settings.h"
#include <time.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>   // strcasecmp, to compare the pipeline's hdrType
#include <math.h>
#include "pointer.h"
#include "buttons.h"
#include "deck.h"
#include "film_light.h"

// How long the controls stay up without receiving a key. Measured by eye on the
// device: close to 4s. Less than that and the user loses the bar mid-read; much
// more and the interface disappears too late and gets in the way of the scene.
#define PLR_POSTERS_TOP 510.0f // film light: "More like this" starts here, and the subtitles stay above
#define PLR_HIDES_MS   5000u   // after the LAST key, never counted from when they appeared
// 10s jump of forward/rewind. It's the Apple remote's step, and it only applies
// with the controls up: blindly, an arrow would be an invisible jump.
#define PLR_JUMP_SEC    10.0f
// HELD FORWARD: the step grows while the key keeps repeating. Without this,
// crossing half an hour of movie at 10 s per press is 180 presses — that was
// the complaint. The steps double and stop at 120 s: more than that and it's
// impossible to stop where you want, because each repeat jumps more than the
// person can read.
#define PLR_JUMP_D1      6     // repeticoes ate 30 s
#define PLR_JUMP_D2     14     // ate 60 s
#define PLR_JUMP_D3     26     // ate 120 s
// With no key for this long, the scrub ends: sends the position to the pipeline
// and resumes. 420 ms is longer than the remote's repeat interval (close to 100
// ms on the C9) and shorter than the reaction time of someone who let go on
// purpose.
#define PLR_SCRUB_END_MS  420u
// The jump is confirmed right after the key stops, but the image needs to stay
// long enough for the person to recognize the chosen frame.
#define PLR_PREVIEW_MS    2800u
// Fallback duration, in seconds, for when the catalog's `meta` brings no movie
// runtime (series bring "3 seasons", which isn't a duration of anything). 1h54
// is just a plausible number so the layout has something to show — as soon as
// the real video comes in, the duration comes from the decoder and this
// constant dies.
#define PLR_DUR_DEFAULT   (114.0f * 60.0f)
// Geometry of the controls block, bottom to top. Everything anchored at the
// screen's BASE:
// it's what doesn't move when the block slides in.
// ---------------------------------------------------------------------------
// WEB APP PLAYER MEASURES
//
// This screen no longer follows the Apple app's player: it follows our web app,
// which is the reference for this legacy variant. The values are the CSS ones
// resolved at 1920x1080, which is where the app runs — in the file they're
// min(Xvw, Ypx) and the TV always hits the ceiling. Each one's origin is noted
// so it can be checked.
//
// The webOS override in components-60.css sets 64px for buttons, 34px for
// icons, 6/14px track, 64px side margin and 48px at the base. We keep only the
// 300/400px gradients that keep text readable over bright video.
#define PLR_PAD_X         64.0f
#define PLR_PAD_Y         48.0f
// Side margin of the footer content, including the progress track.
#define PLR_MARGIN        64.0f
#define PLR_BTN_D         64.0f
#define PLR_BTN_GAP        8.0f
// The bar takes focus via the D-pad and thickens from 6 to 14px, as on webOS.
// The radius is a fraction of the height in this API: 0.5 represents the CSS
// capsule.
#define PLR_RAIL_H       6.0f
#define PLR_RAIL_H_FOCUS 14.0f
#define PLR_RAIL_R       0.5f
#define PLR_GAP_BAR     20.0f
#define PLR_GAP_ROW       16.0f
#define PLR_TIME_H        31.0f
#define PLR_TIME_GAP      12.0f
#define PLR_GRAD_LOW   400.0f
#define PLR_GRAD_TOP    300.0f
// #f5f5f5 = --secondary-color, which is what fills the bar on the web.
#define PLR_FILL_C      (245.0f / 255.0f)

#define PLR_ICON_H       34.0f
// How far the block slides down when hidden. Small on purpose:
// what makes the movement readable isn't the distance, it's the spring added to
// the fade.
#define PLR_SLIDE       46.0f
// Parental guide (.player-parental-*): bar of 6, list indented 20, line of 36
// with 4 gap. They don't go through the ATV block's x2 conversion — the base
// rule isn't redone there.
#define PG_BAR_W         6.0f
// How long the parental guide stays on screen, counting from the first frame
// with an image, and how long the final fade lasts. After that it doesn't come
// back in this playback.
//
// IT WAS SEVEN SECONDS, and the math that justified it measured READING, not
// frames. Seven seconds is enough to read four short lines at 60 fps. On the
// #31 reporter's Samsung the app ran at 1.3-2.6 fps in bad stretches (see #33):
// the staggered entrance alone takes ~1 s, and the full seven seconds fit in
// about TEN drawn frames. For whoever sits in front of the TV that's exactly
// the report — "it appears for a split second and disappears".
//
// Twelve seconds don't fix the fps, and that's not what they're for: they make
// the notice survive a slow device, which is the only thing this number can do
// on its own.
#define PG_SEC_TOTAL      12.0f
// After this the notice no longer comes in: it's a start-of-movie notice, and
// the response may arrive late. See the note in the drawing.
#define PG_LIMIT_SEC     45.0f
#define PG_SEC_OUT       0.8f
#define PG_LIST_PADX     20.0f
#define PG_LINE_H        36.0f
#define PG_LINE_GAP       4.0f
// The veil became the web's two gradients (PLR_GRAD_TOP/BAIXO). It exists so
// text reads over the image — without it, a bright scene erases the title's
// name.

// Ordem de foco do Enhanced webOS: ações de reprodução e, em seguida, ações
// rápidas. A barra de progresso continua como alvo separado.
// 1.6 ROW (measured on Roro's recording of Better Nuvio 1.6.18): one row under
// the bar. Left: play/pause, back 10 s, forward 10 s, restart. Right: episodes,
// up next, cast, playback, next episode, sources, aspect ratio. The focused
// button opens into a pill with its name; DOWN on the row opens "Audio and
// subtitles". CC/AUDIO/INFO/MORE stay as ids for the code that still asks for
// them, but they are no longer buttons.
enum { PLR_PLAY, PLR_BACK10, PLR_ADVANCE10, PLR_RESTART,
       PLR_EPISODES, PLR_UP_NEXT, PLR_CAST, PLR_PLAYBACK, PLR_NEXT,
       PLR_SOURCES, PLR_ASPECT,
       PLR_CC, PLR_AUDIO, PLR_INFO, PLR_MORE,
       PLR_NBTNS };
#define PLR_GROUP_DIR PLR_EPISODES
// Side panels opened from the row (cast, playback). 0 = none.
enum { PNL_NONE, PNL_CAST, PNL_PLAYBACK, PNL_QUEUE, PNL_ASPECT, PNL_PERSON };
static int panelSide, panelFocus, panelTop;
static int personBack;   // Cast row to return to from a filmography
static int sheetIsOpen, sheetPaused;
static Uint32 endSince; static int endHandled;   // end-of-stream fallback
static char pedQueue[32];   // queued title picked in the Up next panel, for app.c
static int queueOthers(int out[QUEUE_MAX]);   // Audio and subtitles sheet state seen last frame

// Scrub in progress: while it applies, posSec belongs to the OWNER and not the
// pipeline.
static int    scrubbing, scrubSteps, scrubWasPlaying;
static Uint32 scrubLast;
static Uint32 previewUntil;
static Uint32 deckStays;          // deck.c: until when the seek view stays after landing
static float  deltaTarget, seekGrows;   // summed seek in s for the "+0:50" pill (markDelta)
static Uint32 deltaUntil;
static float  previewSec;

static int   is_open = 0, leaving = 0, askedQuit = 0;
static int   idx = 0;
static int   is_playing = 1;
// Focused button on the transport row. Starts on PLAY because that's the answer
// nine out of ten openings want: the finger stops at the center and OK decides.
static int   button = PLR_PLAY;
// Keeps the last transport action while visiting CC/Audio/Sources. Coming down
// from the bar, the D-pad returns to it without forcing a trip through the
// shortcuts from the left.
static int   buttonTransport = PLR_PLAY;
static int   moreActions = 0, statsVisible = 0;
// The progress bar is a focus target, as on the web: `.player-progress-shell`
// thickens from 6 to 10px and lightens the track when focused. It's OUTSIDE the
// button enum because it isn't a button — OK on it doesn't 'press' anything,
// and LEFT/RIGHT change meaning (seek, instead of moving focus).
static int   barFocus = 0;
static int   visible = 0;          // controls target (1 = up)
static float anim = 0.0f;          // 0..1 seguindo `visivel`, por mola
// ONLY THE BAR (#128). A seek that starts with the controls hidden (#121)
// raises only the track and time: title, buttons, clock and badges stay out,
// because whoever seeks a point in the movie is looking at the video, and the
// rest of the interface in front of it "distracts". Any other key (DOWN, OK,
// UP) or the pointer brings back the whole controls, as before. `cheio` is the
// spring
// for that rest: 0 with only the bar, 1 with everything.
static int   soBar = 0;
static float full = 1.0f;
// SUBTITLES ABOVE THE CONTROLS (1.6.24, NuvioTV 1.1.0). The draw measures how
// far the bottom subtitle stack must rise to clear what the controls show at
// rest (`subUpTarget`, px); the update springs `subUpA` toward it while the
// controls are up and back to 0 as they hide, so the lines glide with the bar.
static float subUpTarget = 0.0f, subUpA = 0.0f;
static float focusB[PLR_NBTNS];     // focus spring of each button
static float entry = 0.0f;       // 0..1 open/close fade of the screen
// 2.0: the picture the person came from stays up while the source opens and then
// fades out over the video. 1 = only the picture, 0 = only the video.
static int    coverOn(void);
static float  coverA, coverLine;
static int    coverShot;         // the cover is in the snapshot: one quad to fade
static Uint32 coverSince;        // when the video said it was ready
static double coverPos;
static Uint32 lastInput = 0;
// Focus on the "Skip intro/recap" button. It's a real focus target on the web
// (.player-skip-intro-btn.focused); here it lives ABOVE the bar: UP from the
// bar goes to it, DOWN returns, OK skips. When the controls wake with a segment
// on air focus is already born on it — it's what the hand does: "up" and OK.
static int skipFocus = 0;
static int spanSkippable(double *end_pos);

// The player sits over the image and needs a focus that survives both a bright
// and a dark scene. The configured color is still the source, but the center
// gets the same soft blend used on other panels: that way the control is
// recognizable without becoming a neon sticker over the movie.
// 1.6 (Roro's photos of 1.6.18 on a Jade account): the player's focus is WHITE
// with dark ink whatever the accent, and so is the progress fill.
#define PLR_INK   0.067f
#define PLR_INK_I 20
static void colorFocusPlayer(float *r, float *g, float *b) {
  float ar = 1.0f, ag = 1.0f, ab = 1.0f, lum, k = 0.74f;
  lum = 0.2126f * ar + 0.7152f * ag + 0.0722f * ab;
  if (lum > 0.88f) k = 0.97f;
  *r = 0.055f + (ar - 0.055f) * k;
  *g = 0.058f + (ag - 0.058f) * k;
  *b = 0.068f + (ab - 0.068f) * k;
}

static void surfaceFocusPlayer(GfxRect r, float radius, float spring, float a) {
  float fr, fg, fb;
  GfxRect light;
  colorFocusPlayer(&fr, &fg, &fb);
  if (spring > 0.01f) {
    light.x = r.x - r.h * 0.85f; light.y = r.y - r.h * 0.85f;
    light.w = r.w + r.h * 1.7f; light.h = r.h + r.h * 1.7f;
    gfx_rect(light, 0, GFX_SHADOW, 1.0f, 0, 0, 0.5f,
             fr, fg, fb, 0.16f * spring * a);
  }
  gfx_color(r, radius, fr, fg, fb, a);
  gfx_rect(r, 0, GFX_GLOW_TOP, radius, 0.20f, 0, 0.5f,
           1, 1, 1, 0.10f * a);
}
// Moment the IMAGE started (not the screen opening: between the two there's the
// source search, which can take seconds). Zero until it happens. The parental
// guide relies on this to appear ONCE, at the start, and disappear.
static Uint32 startImage = 0;
// When the parental guide badges came on screen. See the note in the drawing.
static Uint32 pgSince;
// THE TWO MEDIA VARIABLES. The whole rest of the file reads only from here —
// when the real video comes in, they're what the decoder fills.
static int   withVideo = 0;
static int   pedTracks = 0;
static int   waitingSource = 0;   // opened without URL, waiting for the addon to answer
// Prefetch of the ASS subtitle holding the video (see player_set_source): the
// url that goes to the pipeline when it finishes. "" = none.


static float posSec = 0.0f;
/* All subtitle formats use the same clock exposed by the media backend. */
static double posSubtitle(void) { return withVideo && !scrubbing ? video_pos() : posSec; }
// Credits are skippable too — it's the web's "Skip Outro".
static int pillNext(void);
static int buildBadges(const char *badges[4], char res[16], char audio[64], int *audioIdx);
// The skip slot. While the Up Next card is up it owns the corner, so there is
// no Skip pill. Once it is dismissed ("Watch credits", Back or Down), the
// slot becomes "Next episode" for the rest of the credits: the way back to
// the next episode that 1.5.77 lacked, and what Plex users keep asking for
// ("Skip credits should start the next episode"). `fim` is -1 for it.
static int spanSkippable(double *end_pos) {
  int kind;
  if (posplay_visible()) return 0;
  if (pillNext()) { if (end_pos) *end_pos = -1.0; return 1; }
  return intro_active(posSec, end_pos, &kind);
}
static float durationSec = PLR_DUR_DEFAULT;
// TheIntroDB's ZERO end means "until the end of the media" (intro.c): aiming at
// end+0.25 there would be a jump to the START of the file — the target resolves
// the null.
static double skipDest(double end_pos) { return end_pos > 0.0 ? end_pos + .25 : durationSec; }
static void triggerSkip(double end_pos);

static char lineEp[220];          // "S1, E1 · <short synopsis>", built on open

// TV CHANNEL (type "channel"/"tv"): no progress to save, no next episode, no
// end — and with the GUIDE as context menu (DOWN/blue open the overlay, CH+/-
// change channel).
//
// The item is FROZEN at open, not re-read from the catalog on each call:
// discovery republishes the whole item vector per row (cat_set_all) DURING
// playback, and the swap makes `idx` point to another title — the channel on
// air became "non-channel", Down went back to only waking the interface and the
// overlay never opened. CatItem is only arrays, the copy is safe.
static int     channelSession;
static CatItem itemChannel;
// MINI-PLAYER (PiP): the channel left full screen but stays on air in a corner.
// `wantsMini` is the CH+/- request made inside the PiP: only it keeps the
// thumbnail on channel change — OK on a channel (guide, home) returns to full
// screen.
static int     mini, wantsMini;
// A film or an episode in the corner (see player_film_minimizable).
static int    miniTop, miniCovered, miniEnded;
static float  miniFocus, miniFocusTo;
static float  miniHint;   // seconds the "Full screen" hint has been on screen
static void togglePlaying(void);
static void resumeStep(double d);
// MINI IN THE GUIDE (25/09/2026): the same "mini" session, but the target is
// the guide's 800x450 PREVIEW and not the screen corner, and with no frame, tag
// or hint — whoever punches the surface and draws around it is the guide. It's
// what makes the channel on air go from full screen to the preview (and back)
// WITHOUT reloading: the pipeline is the same, only the rectangle changes. The
// corner PiP still exists outside the guide (channel opened from Home).
static int     miniGuide;
// THE OPEN TITLE IS A COPY, NOT AN INDEX.
//
// `idx` is a position in the catalog, and the catalog is REPUBLISHED during the
// session — account sync, discovery rebuild, collections arriving. After a
// republish the same position points to ANOTHER title, and everything that read
// cat_item(idx) started talking about it: the art and name on the loading
// screen, the source search target, and even the PROGRESS SAVE (which went to
// the wrong title). @rawldon's report was the visible symptom: on changing
// source, the loading screen flashed the art of a title seen before — because
// player_open reopened by the old index.
//
// The channel already had exactly this protection (itemChannel /
// player_mark_channel), for the same reason. Now EVERY title is copied on open
// and the copy is what counts; the index is re-resolved by IMDb when someone
// needs it (see idxCurrent).
static CatItem itemFixed; static int hasFixed;
static const CatItem *item(void) {
  if (channelSession) return &itemChannel;
  if (hasFixed) return &itemFixed;
  return cat_item(idx);
}
// The CURRENT index of the open title: re-resolved by IMDb, because what was
// stored in `idx` may have been shifted by a republish. Falls back to `idx`
// when the title is no longer in the catalog (or has no IMDb).
static int idxCurrent(void) {
  if (hasFixed && itemFixed.imdb[0]) {
    int i = cat_index_by_imdb(itemFixed.imdb);
    if (i >= 0) return i;
  }
  return idx;
}
static int ehChannel(void) { return channelSession; }
const char *player_id_channel(void) { return channelSession ? itemChannel.imdb : ""; }
// Deterministic marking for whoever ALREADY KNOWS it's a channel (the guide):
// covers the window where a republish lands between cat_append and player_open
// — the item at the index may already be another when player_open reads.
void player_mark_channel(const CatItem *it) {
  if (!it) return;
  channelSession = 1;
  itemChannel = *it;
}
static int epT, epE, pedSource, pedSources, errorSource, pedNextT, pedNextE, pedNextSource;
// Inside player_open: the episode is still the progress one, not the one that
// will play. See the note there — holds off invalidating the source list
// (#101).
static int openingSession;
static int pedGuide, pedZap;   // pedidos de canal: overlay do guia / CH+/-
// EPG index of the channel on air, resolved once per open (-2 = no grid).
static int epgIdx = -1;
// Diagnostics for the next-episode card window. Reset on each episode by
// player_set_episode: a `static int` inside the function would record the FIRST
// playback of the session and stay silent on all others — which is exactly when
// the report happens.
static int credNotified, credEndNotified;
static double credNotifiedEm;
static int introIdx=-1, introT=-1, introE=-1;
static int resumedApplied, resumePct;
static double resumeSec;
static int noResumed;
static int recapHeld;       // the source was asked to wait for the "Where were we?" card
// RESUME A LITTLE BEFORE WHERE IT STOPPED (1.8.0): the exact second lands in the
// middle of a sentence. Right at the start there is nothing to go back over.
#define PLR_RESUME_BACK_SEC 7.0
static double resumeFrom(double sec) {
  return sec > PLR_RESUME_BACK_SEC * 2.0 ? sec - PLR_RESUME_BACK_SEC : sec;
}
// A new load still counts its first seconds while it goes to its place: those are not where
// the film is.
static double landsAt;
static Uint32 landsUntil;
static void playerSeek(double position) { landsUntil = 0; ass_render_gen(subtitle_gen()); video_fetch(position); }
static void playerLand(double position) {
  playerSeek(position);
  landsAt = position; landsUntil = SDL_GetTicks() + 15000u; if (!landsUntil) landsUntil = 1;
}
static ProgLog watchSession;
static Uint32 watchSavedAt;
static int watchPlaying;
// THE PLACE OUTLIVES THE PIPELINE. The TV takes the video away when another app is in
// front, and a source can die in the middle: whatever is loaded next in this session (the
// same source again, or another one) goes back to seenPos, and leaving saves it even with
// nothing loaded. It used to start over at 0:00 (Ray Gunn, 2026-12-24).
#define PLR_AWAY_MS   20000u   // away longer than this: the source is loaded again on return
#define PLR_RESCUE_MS 60000u   // dead twice within this: the source is not worth a third load
#define PLR_STUCK_MS   8000u   // Play after a pause and nothing moves: the source is gone
#define PLR_STUCK_SEEK_MS 20000u   // the same in the middle of a jump, which may be slow
static double seenPos, seenDur;   // the last real place of this session, and its length
static double comeBack;           // where the load on its way goes to
static int    wantsPlay;          // playing or paused as the person left it
static int    away;               // another app is in front
static Uint32 awaySince, rescuedAt, playAskedAt;
static double playAskedPos;
static double toldPos;            // the last place Trakt was told
static int    toldFinished;
static int lengthOff(void);
static float durationOfMeta(const char *meta);
static void watchCheckpoint(int force) {
  if (recap_holds()) return;      // nothing of it was watched yet
  if (!withVideo || !video_ready() || scrubbing || !watchSession.contentId[0] || ehChannel() || watchSession.profile != profiles_active()) return;
  if (lengthOff()) return;
  double pos=video_pos(),dur=video_duration();
  if (pos<1 || (dur>0&&dur<60) || (!resumedApplied&&!noResumed) || comeBack>0) return;
  if (landsUntil) {
    // On its way the clock already says the place it goes to: that is not being there.
    if ((Sint32)(SDL_GetTicks()-landsUntil)<0 && (video_seeking() || pos<landsAt-30.0)) return;
    landsUntil=0;
  }
  if (dur>=60) { seenPos=pos; seenDur=dur; video_recover_by_app(1); }
  Uint32 now=SDL_GetTicks();
  if (!force&&now-watchSavedAt<5000) return;
  if (fabs(pos-watchSession.posSec)<.05 && fabs(dur-watchSession.durSec)<.05) return;
  watchSession.posSec=pos;watchSession.durSec=dur;watchSession.percent=-1;
  watchSavedAt=now;   // refused too (the first seconds of a replay): try in 5 s, not every frame
  if (prog_write_log_local(&watchSession)) {
    cat_reapply_progress();sync_dirty_progress();
  }
}

// "Watch from the beginning" (issue #46): session lock, armed by
// player_of_start after player_open. It must survive the REPEATED CALLS to
// player_set_episode — one of them fires when the episode name arrives late
// (player_update) and would reassign resumePct.
int player_index(void) { return idxCurrent(); }
const char *player_line_episode(void) { return lineEp; }
int  player_asked_guide(void) { int v = pedGuide; pedGuide = 0; return v; }
int  player_asked_zap(void)  { int v = pedZap;  pedZap  = 0; return v; }
void player_episode_current(int *t, int *e) { *t = epT; *e = epE; }
// GUEST STARS: the Cast panel lists the show's cast, then a "Guest stars"
// label row (never focused) and the episode's one-off roles (guests.c).
static Guest guests[GUESTS_MAX];
static int nGuests;
static void updateGuests(void) {
  const CatItem *ci = cat_item(idx);
  nGuests = ci && !ehChannel() && epT > 0 && !strcmp(ci->kind, "series")
              ? guests_copy(ci->imdb, epT, epE, guests, GUESTS_MAX) : 0;
}
static int accountGuests(void) {
  const CatItem *ci = cat_item(idx);
  return ci && !ehChannel() && epT > 0 && !strcmp(ci->kind, "series")
       ? guests_copy(ci->imdb, epT, epE, NULL, GUESTS_MAX) : 0;
}
static int castHeader(void) {
  const CatItem *ci = cat_item(idx);
  return nGuests > 0 ? (ci ? ci->nCast : 0) : -1;
}
int player_asked_sources(void) { int p = pedSources; pedSources = 0; return p; }
int player_chose_source(void) { int p = pedSource; pedSource = 0; return p - 1; }
int player_asked_next_source(void) { int p = pedNextSource; pedNextSource = 0; return p; }
// IS WHAT OPENED THE TITLE AT ALL? (Roro, 2026-12-25, "Werwulf": three sources, each a
// couple of minutes of something else.) Its length against the running time, by the rule
// in source_filter.h. Until the app has moved on (app.c, refuseWrongLength), nothing of
// it counts: no place to resume, no check, no "up next" after two minutes.
static int runtimeMin(void) {
  const CatItem *c = item();
  int min;
  if (!c) return 0;
  if (epT > 0 && epE > 0) {
    for (int i = 0; i < cat_n_episodes(idx); i++) {
      const CatEp *p = cat_episode(idx, i);
      if (p && p->season == epT && p->episode2 == epE && (min = (int)(durationOfMeta(p->duration) / 60.0f)) > 0)
        return min;
    }
    // The show's own is a rough guide: for a short series it is often all of it together.
    // Half an hour is enough to tell two minutes of something else.
    min = (int)(durationOfMeta(c->meta) / 60.0f);
    if (min <= 0) min = stream_minutes();
    return min > 30 ? 30 : min;
  }
  if (!strcmp(c->kind, "series")) return 0;
  min = (int)(durationOfMeta(c->meta) / 60.0f);
  return min > 0 ? min : home_release_minutes(cat_id_source(c));
}
// WHAT A VIDEO OF UNDER TWO MINUTES IS (source_notice.h): NOTICE_*, or -1 while it is being
// found out where its link leads. The running time alone doesn't tell: opened from Find or
// from a row of TMDB's, a show has only its year.
static int noticeOn(void) {
  double sec = video_duration();
  const Stream *s = sec >= 1.0 && sec < NOTICE_MAX_SEC ? stream_item(stream_current()) : NULL;
  return s ? source_notice_look(s->url) : NOTICE_NONE;
}
static int lengthOff(void) {
  const Stream *s;
  // A playlist can still be growing: its length says nothing.
  if (!withVideo || !video_ready() || channelSession || strstr(video_url_current(), "m3u8")) return 0;
  if (noticeOn()) return 1;
  // With "Hide bad sources" off everything else is taken as it comes: the way in when the
  // running time is what's wrong.
  if (!settings_hide_bad_sources()) return 0;
  s = stream_item(stream_current());
  return source_wrong_length(video_duration(), runtimeMin(), epT > 0) ||
         (s && source_notice_by_size(video_duration(), s->sizeMB));
}
static Uint32 lengthOffSince;
int player_wrong_length(double *sec, int *forGood, int *notice) {
  Uint32 now = SDL_GetTicks();
  if (!is_open || errorSource || !lengthOff()) { lengthOffSince = 0; return 0; }
  if (!lengthOffSince) lengthOffSince = now ? now : 1;
  if (now - lengthOffSince < 800u) return 0;      // the TV may correct itself
  if ((*notice = noticeOn()) < 0) return 0;       // the card will say what it was
  *sec = video_duration();
  *forGood = source_fake_for_good(*sec, runtimeMin(), epT > 0);
  return 1;
}
int player_length_right(void) {
  return is_open && withVideo && video_ready() && !channelSession && video_duration() >= NOTICE_MAX_SEC && !lengthOff();
}
// What the opening screen says instead of "Finding a source", until a video plays.
static char waitNote[160];
static const char *waitText(void) {
  return waitNote[0] ? waitNote : i18n(waitingSource ? "Finding a source" : "Opening source");
}
void player_wait_note(const char *text) { snprintf(waitNote, sizeof waitNote, "%s", text ? text : ""); }
// The source leaves and the player waits for another one, as when it opened. `why` is told
// meanwhile, already translated.
void player_drop_source(const char *why) {
  snprintf(waitNote, sizeof waitNote, "%s", why ? why : "");
  if (withVideo) video_stop();
  tracks_new_source();   // what was decided on this file's tracks says nothing of the next
  video_recover_by_app(0);
  withVideo = 0; waitingSource = 1; errorSource = 0; is_playing = 1;
  startImage = 0; posSec = 0.0f; endSince = 0; endHandled = 0; lengthOffSince = 0;
  coverShot = 0; coverA = 1.0f; coverLine = 0.0f; coverSince = 0;
  { int min = runtimeMin(); durationSec = min > 0 ? min * 60.0f : PLR_DUR_DEFAULT; }
}

int player_asked_next(int *t,int *e) {
  if(!pedNextT||!pedNextE)return 0;
  if(t)*t=pedNextT;if(e)*e=pedNextE;pedNextT=pedNextE=0;return 1;
}
const CatEp *player_next_episode(void) {
  const CatEp *best=NULL;
  for(int i=0;i<cat_n_episodes(idx);i++) {
    const CatEp *p=cat_episode(idx,i);if(!p)continue;
    if(p->season<epT||(p->season==epT&&p->episode2<=epE))continue;
    if(!best||p->season<best->season||
       (p->season==best->season&&p->episode2<best->episode2))best=p;
  }
  return best;
}
// THE ERROR CARD'S REASON (issue #112). The card always said "Couldn't open the
// source / Open Sources to pick another option" — and for a channel with no
// source at all both sentences are false: nothing was opened, and the Sources
// sheet would be empty. In the #112 log (Samsung, id 1647) there were eight
// channels in a row with "no source works", and the report is "black screen".
// With the reason, the card says WHO answered what ("FrostView TV has no source
// for this channel right now"). Empty = the generic sentences. Already
// translated by the caller; txt_line tries to translate again, finds no key and
// leaves it as is.
static char errorTitle[160], errorHint[160];
// THE ERROR SCREEN'S TWO BUTTONS (1.8.0): 0 = try the next source, 1 = all
// sources. With nothing else in the list only the second one exists.
static int   errorButton;
static float errorBtnA[2];
static int errorHasNext(void) { return stream_n() > 1; }
static void errorPress(int b) {
  if (b == 0 && errorHasNext()) pedNextSource = 1; else pedSources = 1;
}
void player_error_source(void) {
  if (!errorSource) { errorButton = 0; errorBtnA[0] = 1.0f; errorBtnA[1] = 0.0f; }
  waitingSource = 0; errorSource = 1; visible = 1; is_playing = 0; soBar = 0;
  errorTitle[0] = errorHint[0] = 0;   // an error without a reason doesn't inherit the previous one's
}
void player_error_source_reason(const char *title_text, const char *hint) {
  player_error_source();
  snprintf(errorTitle, sizeof errorTitle, "%s", title_text ? title_text : "");
  snprintf(errorHint, sizeof errorHint, "%s", hint ? hint : "");
}
// THE VIDEO DIDN'T OPEN. It's almost always the source; but when the LS2 hub
// denied registration (logs 1720-1774: PERMISSION in every session) no source
// would open, and "couldn't open the source" sent the person to change source
// for nothing. The hint says "may": that restarting/reinstalling fixes it
// wasn't proven.
static void errorNoVideo(void) {
  if (video_log_denied())
    player_error_source_reason(i18n("The TV didn't let the app use the video player"),
        i18n("Restarting the TV or reinstalling the app may fix it."));
  else player_error_source();
}
// PLAIN-LANGUAGE REASON for a source that failed with no reason from app.c
// (1.6.22, Nuvio-KE 1.1 "plain-language playback errors"). Only what the app
// actually knows: the addon's own "not cached" mark and the TV pipeline's
// error code. Anything else keeps an honest generic sentence.
static void explainError(const char **t, const char **d) {
  const Stream *s = stream_item(stream_current());
  int cod = video_error_code();
  if (s && s->outsideCache) {
    *t = "Your debrid service is still downloading this file";
    *d = "It isn't ready to play yet. Try again in a few minutes, or use another source.";
  } else if (cod == 202) {
    *t = "This source's link no longer leads to the file";
    *d = "Addon links expire after a while. Another source, or Reload in Sources, usually fixes it.";
  } else if (cod == 203) {
    *t = "This source's server sent a web page instead of the video";
    *d = "It refused the request or the link expired. Another source usually works.";
  } else if (cod) {
    *t = "The TV's player couldn't play this file";
    *d = "It may be a format the TV can't play. An MP4 source is usually the safest bet on an LG.";
  } else {
    *t = "This source didn't open";
    *d = "The link may have expired or the server didn't answer in time. Another source usually works.";
  }
}
// Undoes the one above when the source that seemed dead delivers again. See the
// note on the channel watchdog in app.c.
void player_clear_error_source(void) { if (errorSource) { errorSource = 0; is_playing = 1; } }
// State read for app.c's channel watchdog: a live source that failed (or
// doesn't open in time) should switch to the next in the list by itself.
int  player_source_failed(void) { return errorSource; }
// The video pipeline is SHARED: the detail page trailer plays through it too.
// "The video is delivering" only refutes the error card if the delivering video
// was opened BY THIS player SESSION — see app.c.
int  player_has_video(void) { return withVideo; }
// Arms AFTER player_open + player_set_episode: from here on the session ignores
// the saved point, including on late re-calls of player_set_episode. The saved
// progress is NOT erased — starting from zero unmarks nothing (same rule as the
// web: startOver only skips the seek).
void player_of_start(void) { noResumed = 1; resumePct = 0; resumeSec = 0; }
static void resetDelaySubtitle(void);
void player_set_episode(int t, int e) {
  const CatItem *c = item();
  int episodePrevT = epT, episodePrevE = epE;
  epT = t; epE = e; lineEp[0] = 0;
  // Guest stars of this episode for the Cast panel, asked ahead so the
  // panel opens complete.
  if (c && !channelSession && t > 0 && e > 0 && !strcmp(c->kind, "series"))
    guests_request(c->imdb, c->tmdb, t, e);
  // What the pause screen tells about the title: director, genres, age rating.
  if (c && !channelSession) title_facts_request(c->imdb, c->tmdb, !strcmp(c->kind, "series"));
  resumePct = 0;
  resumeSec = 0;
  // !channelSession: a channel has no resume, and if the index was already
  // remapped the "progress" read there would be some other title's.
  if (c && !channelSession && !noResumed && c->progress > 0 && c->progress < 90 &&
      (strcmp(c->kind,"series") || (t==c->season && e==c->episode2))) resumePct=c->progress;
  if (c && !channelSession && !noResumed) {
    char key[96]; ProgLog saved;
    int accountSeason = c->imdbSource[0] && c->seasonSource > 0 && t == c->seasonSource ? 1 : t;
    prog_key(key, sizeof key, c->imdb, accountSeason, e);
    if (prog_by_key(key, &saved) && saved.posSec >= 1 && !prog_done(&saved)) resumeSec = saved.posSec;
    else if (c->posSec >= 1 && c->progress < 90 &&
             (strcmp(c->kind,"series") || (c->season == t && c->episode2 == e))) resumeSec=c->posSec;
  }
  // MOVIES ALSO ASK FOR MARKERS, and until now didn't: this line turned the
  // module off and returned. It made sense while the source was api.introdb.app,
  // which is indexed by episode; TheIntroDB answers by imdb alone and returns
  // the movie's credits (see intro.h). Without this, a movie only had the
  // Matroska chapter — and in an MP4, nothing.
  if (!c) { epT = epE = 0; intro_disable(); seekr_close(); return; }
  if (strcmp(c->kind, "series")) {
    epT = epE = 0;
    watchSession.season=watchSession.episode2=0;
    snprintf(watchSession.videoId,sizeof watchSession.videoId,"%s",watchSession.contentId);
    if (openingSession) seekr_prepare(c->imdb, c->tmdb, 0, 0);
    if (idx != introIdx || introT || introE) {
      introIdx = idx; introT = introE = 0;
      intro_request(c->imdb, 0, 0);
      credNotified = credEndNotified = 0; credNotifiedEm = 0;
    }
    return;
  }
  if (epT < 1) epT = c->season > 0 ? c->season :
                         c->seasonSource > 0 ? c->seasonSource : 1;
  if (c->imdbSource[0] && c->seasonSource > 0 && epT == 1) epT = c->seasonSource;
  if (epE < 1) epE = c->episode2 > 0 ? c->episode2 : 1;
  if (openingSession || epT != episodePrevT || epE != episodePrevE) {
    previewUntil = 0;
    watchSession.again = watched_ep_state(cat_id_source(c), epT, epE) == 1;
    seekr_prepare(cat_id_source(c), c->imdbSource[0] ? 0 : c->tmdb, epT, epE);
  }
  watchSession.season=c->imdbSource[0]&&c->seasonSource>0&&epT==c->seasonSource?1:epT;
  watchSession.episode2=epE;
  snprintf(watchSession.videoId,sizeof watchSession.videoId,"__nuvio_episode__:%d:%d",watchSession.season,epE);
  if(!noResumed) {
    char key[96];ProgLog saved;prog_key(key,sizeof key,c->imdb,watchSession.season,epE);
    if(prog_by_key(key,&saved)&&saved.posSec>=1&&!prog_done(&saved))resumeSec=saved.posSec;
  }
  // The time correction belongs to the episode played. This function can be
  // called repeatedly for the SAME episode while the data arrives.
  if (!openingSession && (epT != episodePrevT || epE != episodePrevE)) {
    resetDelaySubtitle();
    seenPos = seenDur = comeBack = 0.0; toldPos = 0.0; toldFinished = 0;
  }
  // THE SOURCES ARE THIS EPISODE'S, AND ONLY ITS — issue #101.
  //
  // streams.c's list is a single global one, and nothing invalidated it on
  // changing
  // episode: going down from E5 to E6 in the carousel played E5's source, and
  // the "Sources" sheet inside the player listed E5's. The only path that got
  // it right was hold-OK on the card, which redoes the search before opening
  // the sheet — and that's why the reporter (#101) described that as the way to
  // "confirm".
  //
  // THIS FUNCTION IS THE FUNNEL: every path that changes episode goes through
  // it (episode sheet, auto next, detail card, CW). Discarding here covers all
  // four at once, instead of a guard per caller.
  //
  // ONLY WHEN THE LIST IS FOR ANOTHER TARGET. The search the detail page
  // already did for THIS episode still counts; always throwing it away would
  // cost one more search (and seconds of loading screen) on every playback that
  // was already right. And this function is re-called per frame while the
  // episode name hasn't arrived (player_update), so "always" would be every
  // frame.
  if (cat_id_source(c)[0]) {
    char target[64];
    snprintf(target, sizeof target, "%s:%d:%d", cat_id_source(c), epT, epE);
    if (!openingSession && stream_n() > 0 && !stream_list_of_target(target))
      stream_invalidate("episode changed");
  }
  // S/E stays S/E in English, and the built sentence matches no key:
  // i18n goes on the FORMAT. See lang.h and issue #12.
  snprintf(lineEp, sizeof lineEp, i18n("S%dE%d"), epT, epE);
  if (epT == c->season && epE == c->episode2 && c->nameEpisode[0])
    snprintf(lineEp, sizeof lineEp, i18n("S%dE%d · %s"), epT, epE, c->nameEpisode);
  for (int i = 0; i < cat_n_episodes(idx); i++) {
    const CatEp *ep = cat_episode(idx, i);
    if (ep && ep->season == epT && ep->episode2 == epE) {
      snprintf(lineEp, sizeof lineEp, i18n("S%dE%d · %s"), epT, epE, ep->name_str);
      break;
    }
  }
  if(idx!=introIdx||epT!=introT||epE!=introE){
    introIdx=idx;introT=epT;introE=epE;intro_request(cat_id_source(c),epT,epE);
    credNotified=credEndNotified=0;credNotifiedEm=0;
  }
}

// --- duration from the catalog's free text ----------------------------- The
// `meta` field is prose, not data: "2023 · 3 h 28 min" for a movie and "2022 ·
// 3 seasons" for a series. Instead of a positional parser (which breaks on the
// first title with a different format), I look only for the two number+unit
// pairs anywhere in the string. Finding NEITHER, I return 0 and the caller
// falls back to the default — which is the correct case for series.
static float durationOfMeta(const char *meta) {
  if (!meta) return 0.0f;
  float h = 0.0f, m = 0.0f;
  int found = 0;
  for (const char *p = meta; *p; p++) {
    if (*p < '0' || *p > '9') continue;
    float v = 0.0f;
    while (*p >= '0' && *p <= '9') { v = v * 10.0f + (*p - '0'); p++; }
    while (*p == ' ') p++;
    // "min" must be tested BEFORE "m": otherwise every "min" becomes minutes by
    // accident of the prefix — which would even work here, but would hide the
    // bug for the day a new unit starting with m appears.
    if (!strncmp(p, "min", 3))    { m = v; found = 1; p += 2; }
    else if (*p == 'h')           { h = v; found = 1; }
    if (!*p) break;
  }
  return found ? (h * 3600.0f + m * 60.0f) : 0.0f;
}

// Cuts the synopsis at the first sentence, without exceeding `maxBytes`. The
// cut respects UTF-8: catalog titles are in Portuguese and cutting in the
// middle of a "ç" or "ã" produces an empty box in the font, not a missing
// accent.
static void phraseFirst(char *dst, size_t n, const char *src, size_t maxBytes) {
  if (!src || !*src) { dst[0] = 0; return; }
  if (maxBytes > n - 4) maxBytes = n - 4;
  size_t i = 0, cut = 0;
  for (; src[i] && i < maxBytes; i++)
    if (src[i] == '.') { cut = i; break; }
  if (!cut) {
    cut = i;
    // back up to the start of a character (continuation bytes are 10xxxxxx)
    while (cut > 0 && ((unsigned char)src[cut] & 0xC0) == 0x80) cut--;
    while (cut > 0 && src[cut - 1] == ' ') cut--;
  }
  memcpy(dst, src, cut);
  dst[cut] = 0;
  if (src[i] && src[i] != '.') strncat(dst, "\xe2\x80\xa6", n - strlen(dst) - 1);
}

// --- ASPECT MODES ------------------------------------------------------ The
// port from web to native. On the web the mode touches two things on the
// <video> element: `object-fit` and a `transform: scale()`. Here there's no
// element — there's a hardware plane positioned by video_window() — so the two
// become ONE
// thing: the plane's rectangle.
//
// The translation is literal and in this order, same as the web's
// resolveAspectRender:
// 1. the rectangle the mode's object-fit would produce (contain/cover/fill);
// 2. multiplied by the mode's scale (resolveAspectScale), around the
// screen CENTER — which is the `transform-origin: center center` there. The
// rectangle here is VIRTUAL: it can go off screen, and going off screen is what
// "crop" means. But it is NOT what's sent to the plane — see applyAspect, which
// converts it into source + destination.
//
// MEASURED MISTAKE, worth writing down because reading the web leads to it: I
// sent this rectangle straight to the ACB, with negative x/y and size bigger
// than the screen. The ACB accepted all four calls without complaint and the
// log looked nice — [video] window -144,-81  2208x1242 full=0   <- Slight zoom
// (1.15) [video] window -326,-184 2573x1447 full=0   <- Cinema zoom (1.34)
// [video] window -528,-297 2976x1674 full=0   <- Ultra zoom  (1.55) — matching
// the web's resolveAspectRender to the pixel. And the SCREEN WENT BLACK in all
// three. Accepting the call isn't displaying: a hardware plane doesn't discard
// the excess as the browser compositor does with transform:
// scale(), so a rectangle outside the panel doesn't become a crop, it becomes
// an invalid rectangle and the plane goes dark. Only ORIGINAL showed an image,
// being the only one with scale 1. The lesson: `resolveAspectScale` was exactly
// the part of the web that DOESN'T translate, because the half that did the
// cropping on the web isn't even in the file.
//
// You CAN'T check this by screenshot: during playback /tmp/nuvio-shot.bmp comes
// out BLACK where the video is, because the plane sits behind the GL surface
// and glReadPixels doesn't see it. And that blindness let the mistake through —
// the log said success, the screenshot was black anyway, and only whoever
// looked at the TV saw it. Checking zoom requires looking at the device.
static int    aspect = PLR_ASP_ORIGINAL;
static Uint32 toastUntil = 0;      // until when the mode notice stays up
// Notice text when it's NOT the aspect mode (empty = mode label). Today only
// unsupported audio uses it: one notice per source, see player_update.
static char   toastText[160];
static int    warnedAudio;
static char   dirPrefs[512];

// Labels in Portuguese. The web's are "Fit (Original)", "Crop", "Stretch",
// "Slight/Cinema/Ultra Zoom", "Fit Height", "Fit Width" — the rest of the app
// speaks Portuguese, so translating here is what keeps the screen coherent.
static const char *ASP_LABEL[PLR_ASP_N] = {
  "Original", "Crop", "Stretch", "Slight zoom",
  "Cinema zoom", "Ultra zoom", "Fit height", "Fit width"
};

const char *player_aspect_label(int mode) {
  if (mode < 0 || mode >= PLR_ASP_N) mode = PLR_ASP_ORIGINAL;
  return ASP_LABEL[mode];
}
int player_aspect(void) { return aspect; }

// Where the chosen mode is saved. IT WAS SDL_GetBasePath()+"art" directly — the
// ART folder (poster/backdrop cache), not the DATA one. On the Mac both live in
// the same place and nobody noticed; on the real device they're different
// directories (see data_start/data_dir), and only the DATA one is what main.c
// treats as persistent — and what settings_dir receives too. Saving
// subtitle/aspect in the wrong folder is the kind of bug that vanishes on
// reopening the app: the TV kills the process (there's never a clean exit), and
// what survives is only what was written to the real data directory. ISSUE #42:
// "Settings are not getting saved (player caption settings)".
//
// player_dir() is called by main.c with data_dir() (the same value settings_dir
// receives); SDL_GetBasePath()+"art" stays as last resort for whoever calls
// player_open without going through main.c (tests).
static int prefsLoaded;
void player_dir(const char *dir) {
  if (!dir || !*dir) return;
  snprintf(dirPrefs, sizeof dirPrefs, "%s", dir);
  prefsLoaded = 0;       // called again when the file came back from a copy (backup.h)
}
static const char *prefsFile(void) {
  static char path_str[600];
  if (!dirPrefs[0]) {
    char *base = SDL_GetBasePath();
    if (base) { snprintf(dirPrefs, sizeof dirPrefs, "%sart", base); SDL_free(base); }
    else      snprintf(dirPrefs, sizeof dirPrefs, "/tmp/art");
  }
  snprintf(path_str, sizeof path_str, "%s/player.txt", dirPrefs);
  return path_str;
}

// SUBTITLE STYLE: a DEVICE preference, like the aspect — it doesn't go in
// ajustes.txt, which mirrors the web app's layout keys. Default: Netflix Sans
// Regular, white, no background, center position and drop shadow.
static VideoSubtitleStyle subStyle = { 100, 0, 0, 5, 2, 0, 0, 0, TXT_FAMILY_NETFLIX };
static void colorSubtitle(int i, int *r, int *g, int *b);
// Speed factor of an external subtitle made for another frame rate (autosync):
// media time = file time * subScale + delay. 1 = same rate.
static double subScale = 1.0;
static int subPieceN;
static double subPieceIni[PLAYER_SUB_MAX_PIECES], subPieceExtra[PLAYER_SUB_MAX_PIECES];
static void resetDelaySubtitle(void) {
  subStyle.delayMs = 0;
  subScale = 1.0;
  subPieceN = 0;
  video_subtitle_style(&subStyle);
}
// See player_sub_style_did_play, in player.h: what the person changed wins over
// what the ASS file asks for. Persisted along with the rest — the preference
// can't last only until the TV is turned off.
static int subPlayed = PLR_SUB_NOTHING;

static void prefsRead(void) {
  FILE *f = fopen(prefsFile(), "r");
  char key2[64]; int v;
  int hasSize = 0, scaleWeb = 0;
  prefsLoaded = 1;
  if (!f) return;
  while (fscanf(f, "%63s %d", key2, &v) == 2) {
    // A value from another version (or a hand-edited file) falls back to the
    // default instead of indexing outside the label vector.
    if (!strcmp(key2, "aspecto") && v >= 0 && v < PLR_ASP_N) aspect = v;
    else if (!strcmp(key2, "leg_tamanho")) {
      /* Migrates the old 0..4 file without losing the device preference. */
      static const int old[5]={60,80,120,160,200};
      if(v>=0&&v<=4) { subStyle.size2=old[v]; hasSize=1; }
      else if(v>=50&&v<=200) { subStyle.size2=(v/10)*10; hasSize=1; }
    }
    else if (!strcmp(key2, "leg_escala_web") && v == 1) scaleWeb = 1;
    else if (!strcmp(key2, "leg_cor")     && v >= 0 && v < VIDEO_SUB_NCORES) subStyle.color = v;
    else if (!strcmp(key2, "leg_fundo")   && v >= 0 && v <= 4)  subStyle.bg = v;
    else if (!strcmp(key2, "leg_pos")     && v >= 0 && v <= 7)
      subStyle.pos2 = v == 0 ? -20 : 5 + (v - 3) * 10;
    else if (!strcmp(key2, "leg_pos_v2") && v >= -20 && v <= 50 && v % 5 == 0)
      subStyle.pos2 = v;
    else if (!strcmp(key2, "leg_borda")   && v >= 0 && v <= 2)  subStyle.border = v ? 2 : 0;
    else if (!strcmp(key2, "leg_opacidade") && v >= 0 && v <= 3) subStyle.opacity = v;
    else if (!strcmp(key2, "leg_negrito") && v >= 0 && v <= 1) subStyle.bold_on = v;
    else if (!strcmp(key2, "leg_fonte") && v >= 0 && v < TXT_FAMILY_N) subStyle.source2 = v;
    else if (!strcmp(key2, "leg_tocado")  && v >= 0) subPlayed = v;
  }
  fclose(f);
  // The old table opened 40 px at 100%; Enhanced opens 48 px. Keep the VISUAL
  // size of existing settings when moving to the same web scale.
  if (hasSize && !scaleWeb) {
    int pct = ((subStyle.size2 * 5 + 3) / 6 + 5) / 10 * 10;
    subStyle.size2 = pct < 50 ? 50 : pct > 200 ? 200 : pct;
  }
}

static void prefsWrite(void) {
  FILE *f = fopen(prefsFile(), "w");
  if (!f) return;
  fprintf(f, "aspecto %d\n", aspect);
  fprintf(f, "leg_tamanho %d\n", subStyle.size2);
  fprintf(f, "leg_escala_web 1\n");
  fprintf(f, "leg_cor %d\n",     subStyle.color);
  fprintf(f, "leg_fundo %d\n",   subStyle.bg);
  fprintf(f, "leg_pos_v2 %d\n",  subStyle.pos2);
  fprintf(f, "leg_borda %d\n",   subStyle.border);
  fprintf(f, "leg_opacidade %d\n", subStyle.opacity);
  fprintf(f, "leg_negrito %d\n", subStyle.bold_on);
  fprintf(f, "leg_fonte %d\n", subStyle.source2);
  fprintf(f, "leg_tocado %d\n", subPlayed);
  fclose(f);
  data_mark_dirty(0);   // IDBFS (Samsung): ver o gravador de settings.c
}

// Read by the tracks sheet, which is what draws the controls, and by Settings before
// any film was opened: writing the style then must not lose what the file had.
VideoSubtitleStyle *player_sub_style(void) {
  if (!prefsLoaded) prefsRead();
  return &subStyle;
}
void player_sub_sync_clear(void) {
  subScale = 1.0;
  subPieceN = 0;
  if (subStyle.delayMs) {
    subStyle.delayMs = 0;
    video_subtitle_style(&subStyle);
  }
}
double player_sub_time_file(double posSec) {
  double u = posSec - subStyle.delayMs / 1000.0;
  for (int k = subPieceN - 1; k >= 0; k--)
    if (u >= subPieceIni[k]) return (u - subPieceExtra[k]) / subScale;
  return u / subScale;
}
void player_sub_pieces_set(int n, const double *start, const double *extra) {
  subPieceN = 0;
  for (int k = 0; k < n && k < PLAYER_SUB_MAX_PIECES && start && extra; k++) {
    if (!isfinite(start[k]) || !isfinite(extra[k]) || fabs(extra[k]) > 600) { subPieceN = 0; return; }
    subPieceIni[k] = start[k]; subPieceExtra[k] = extra[k]; subPieceN = k + 1;
  }
}
int player_sub_pieces(double *start, double *extra) {
  for (int k = 0; k < subPieceN; k++) {
    if (start) start[k] = subPieceIni[k];
    if (extra) extra[k] = subPieceExtra[k];
  }
  return subPieceN;
}
void player_sub_scale_set(double scale) {
  subScale = isfinite(scale) && scale > 0.8 && scale < 1.25 ? scale : 1.0;
}
double player_sub_scale(void) { return subScale; }
int player_sub_sync_speech(double posSec, double startSpeech) {
  if (!isfinite(posSec) || !isfinite(startSpeech)) return 0;
  double delay = (posSec - startSpeech * subScale - .3) * 1000.0;
  if (fabs(delay) > 600000) return 0;
  subStyle.delayMs = (int)llround(delay);
  subPieceN = 0;
  player_sub_style_changed();
  return 1;
}
void player_sub_style_changed(void) {
  int r, g, b;
  video_subtitle_style(&subStyle);
  colorSubtitle(subStyle.color, &r, &g, &b);
  ass_render_set_style(subStyle.bold_on, subStyle.border != 0,
                           (r << 16) | (g << 8) | b,
                           subStyle.bg, subStyle.pos2);
  prefsWrite();
}
void player_sub_style_did_play(int fields) {
  if (fields == PLR_SUB_NOTHING) subPlayed = PLR_SUB_NOTHING;
  else subPlayed |= fields;
}
int player_sub_style_played(int field) { return (subPlayed & field) != 0; }

// Aspect of the decoded FRAME. Without videoInfo yet, 16:9 — which is the
// aspect of almost every delivered file, and the assumption that makes
// "Original" open full screen instead of flashing a wrong band for a second.
static float aspectFrame(void) {
  int w = video_width(), h = video_height();
  if (w > 0 && h > 0) return (float)w / (float)h;
  return NV_SCREEN_W / NV_SCREEN_H;
}

typedef struct { float x, y, w, h; } PlrRect;
static PlrRect miniDest(void);
// VIDEO WINDOW ANIMATION between two rectangles (full screen <-> guide
// preview). In spaced steps, like the credits panel's shrink: each step is a
// message to the pipeline, so there are PLR_ENC_STEPS of them in ~450 ms, and
// not one per frame. While animating, applyAspect doesn't touch the plane — the
// animation's end is what delivers the final destination.
static int     janActive;
static float   janT;
static Uint32  janEm;
static PlrRect janOf, janTo, janNow;

// THE CORNER COMES AND GOES WITH A FADE (2.0), and the video plane moves only
// while nothing of it shows. Moving it in steps was 12 visible jumps of up to 300
// px, and the TV gives no promise about how soon each step lands. So: the page
// closes over the video where it is, the plane goes to its new place (one
// message instead of 12), and the page opens there.
enum { CN_STILL, CN_CLOSE, CN_MOVED, CN_OPEN };
static int     cnPhase, cnToFull;   // where it is going
static int     cnAtFull;            // where the plane is: the whole screen or cnAt
static PlrRect cnAt;
static float   cnK = 1.0f;          // how open, before the easing
static float   cnCover;             // 0..1, a sheet is on top of the corner
static int     wasLoading;          // the opening screen (not the cover) was up
static float   coverSeen(void);
static float   leaveK;              // 0..1, the film going down to black on the way out
static int     cnEnd;               // Back on the corner: fading out before it ends
static int     darkAsked;           // by the app, in this frame
static float   darkK;               // 0..1, the same for another episode of the film
static float   cnGone;              // the corner was closed: black, fading out
static PlrRect cnGoneAt;
static int     cnWaited;
static unsigned long cnRefused;
#define CN_PAGE_MS   260.0f   // the page over the full-screen video
#define CN_CLOSE_MS  160.0f   // the corner closing
#define CN_OPEN_MS   220.0f
#define CN_MOVE_MS    90      // for the plane to get there

static PlrRect aspectRect(int mode) {
  const float screen = NV_SCREEN_W / NV_SCREEN_H;
  float q = aspectFrame();
  float bw, bh, sx = 1.0f, sy = 1.0f;
  PlrRect r;
  if (q <= 0.0f) q = screen;

  // 1) the mode's object-fit. The three cases are those of
  //   ASPECT_MODE_DEFINITIONS.
  switch (mode) {
    case PLR_ASP_STRETCH:                       // fill
      bw = NV_SCREEN_W; bh = NV_SCREEN_H;
      break;
    case PLR_ASP_CROP:                          // cover
    case PLR_ASP_ZOOM_LIGHT:
    case PLR_ASP_ZOOM_CINEMA:
    case PLR_ASP_FIT_HEIGHT:
      if (q > screen) { bh = NV_SCREEN_H; bw = bh * q; }
      else          { bw = NV_SCREEN_W; bh = bw / q; }
      break;
    default:                                    // contain
      if (q > screen) { bw = NV_SCREEN_W; bh = bw / q; }
      else          { bh = NV_SCREEN_H; bw = bh * q; }
      break;
  }

  // 2) the mode's scale, copied line by line from resolveAspectScale.
  switch (mode) {
    case PLR_ASP_CROP:        sx = sy = (q > screen) ? q / screen : screen / q; break;
    case PLR_ASP_STRETCH:     if (q > screen) sy = q / screen; else sx = screen / q; break;
    case PLR_ASP_ZOOM_LIGHT:   sx = sy = PLR_ZOOM_LIGHT;   break;
    case PLR_ASP_ZOOM_CINEMA: sx = sy = PLR_ZOOM_CINEMA; break;
    case PLR_ASP_ZOOM_ULTRA:  sx = sy = PLR_ZOOM_ULTRA;  break;
    case PLR_ASP_FIT_HEIGHT:  if (q > screen) sx = sy = q / screen; break;
    case PLR_ASP_FIT_WIDTH: if (q < screen) sx = sy = screen / q; break;
    default: break;   // ORIGINAL: contain and nothing else
  }

  r.w = bw * sx;
  r.h = bh * sy;
  r.x = (NV_SCREEN_W - r.w) * 0.5f;
  r.y = (NV_SCREEN_H - r.h) * 0.5f;
  return r;
}

// The mode's VISIBLE rectangle: the virtual rectangle clipped by the screen.
// It's what the GL hole follows and what becomes the plane's destination.
static PlrRect aspectVisible(int mode) {
  PlrRect r = aspectRect(mode), d;
  d.x = r.x < 0.0f ? 0.0f : r.x;
  d.y = r.y < 0.0f ? 0.0f : r.y;
  d.w = (r.x + r.w > NV_SCREEN_W ? NV_SCREEN_W : r.x + r.w) - d.x;
  d.h = (r.y + r.h > NV_SCREEN_H ? NV_SCREEN_H : r.y + r.h) - d.y;
  if (d.w < 0.0f) d.w = 0.0f;
  if (d.h < 0.0f) d.h = 0.0f;
  return d;
}

// SHRINK THE VIDEO FOR THE CREDITS PANEL.
//
// Owner's request, "like Netflix": when the credits start, the movie recedes to
// a corner and the cards sit OUTSIDE the image, instead of on top of it. Here
// that isn't a CSS transform — the video is a hardware plane behind the GL
// surface, and receding means sending the ACB a smaller destination rectangle
// (see the long note in video_window).
//
// NOT ANIMATED PER FRAME, and that's the decision that matters: each change is
// a luna call to the pipeline, and this file already records that sending four
// seek positions in a row preceded the pipeline's death. There are few steps,
// spaced out, and the result reads as movement without turning a visual effect
// into a flood of commands on the device.
// 0.52 and 48 aren't taste, they're the math to fit. The related panel measures
// header (~40) + 18 + poster (318) + label (44) = ~420. With the video at 52%
// of 1080 and 48 of breathing room at the top, it ends at 609 and 471 are left
// to the bottom margin — the panel fits whole BELOW the image, which was the
// request. Going up to 0.62 gives back 346 of space and the cards cover the
// movie again.
#define PLR_ENC_TARGET      0.52f   // fraction of the screen the shrunk video takes
#define PLR_ENC_TOP      48.0f   // breathing room above the video when shrunk
// More and shorter steps than the first version (it was 6 x 70 ms), and with a
// CURVE instead of a constant step: the owner saw it and asked for more
// smoothness. The cost is still one pipeline call per step, so the smoothness
// comes mainly from the curve — starting and ending slowly hides the movement's
// discrete nature much better than doubling the number of calls.
#define PLR_ENC_STEPS      12
#define PLR_ENC_MS         38u    // entre um degrau e o seguinte

static float  shrinks = 1.0f;     // 1 = full screen
static float  shrinksTarget = 1.0f;
static float  shrinksT;           // 0 = full screen, 1 = shrunk
static Uint32 shrinksEm;

// Symmetric acceleration and deceleration (smoothstep). Without it the steps
// are all the same size and the eye reads each one.
static float smoothEnc(float t) {
  if (t <= 0.0f) return 0.0f;
  if (t >= 1.0f) return 1.0f;
  return t * t * (3.0f - 2.0f * t);
}

// The plane's destination, with the shrink already applied. Anchored at the
// TOP: the panel lives at the bottom, so the space that opens must be below.
static PlrRect destWithIndent(PlrRect d) {
  float k = shrinks;
  PlrRect o;
  if (k > 0.999f) return d;
  o.w = d.w * k;
  o.h = d.h * k;
  o.x = d.x + (d.w - o.w) * 0.5f;
  o.y = PLR_ENC_TOP;
  if (o.y + o.h > NV_SCREEN_H) o.y = NV_SCREEN_H - o.h;
  if (o.y < 0.0f) o.y = 0.0f;
  return o;
}

// Sends the mode to the hardware plane. Called on open, on mode change and when
// videoInfo arrives — before it the frame's aspect is a guess, and the mode
// computed with the guess would be wrong exactly on widescreen movies, which
// are the reason all this exists.
//
// HERE WAS THE MISTAKE that left the screen black in every zoom mode. I sent
// the VIRTUAL rectangle straight to the plane — with negative x/y and size
// bigger than the screen — assuming the excess would go out the edge, as on the
// web. On the web the browser compositor discards the excess; a hardware plane
// has no such step, and a rectangle outside the panel isn't a crop, it's an
// invalid rectangle: the plane goes dark. Only ORIGINAL survived, being the
// only one with scale 1.
//
// The right math is the INVERSE: the destination never leaves the screen, and
// zoom becomes a SMALLER piece of the SOURCE. The virtual rectangle stays the
// same as the web's — it just stops being what's sent and becomes what's USED
// TO CALCULATE which slice of the frame falls inside the screen.
// Defined below, next to the mode cycle: whoever applies needs it first.
static int modeNeedsCrop(int mode);

static void applyAspect(void) {
  PlrRect r, d;
  float qw, qh;
  int sx, sy, sw, sh;
  if (!withVideo) return;
  if (janActive || (cnPhase != CN_STILL && !cnAtFull)) return;

  // In PiP every recompute lands on the thumbnail — the new source's videoInfo
  // on a zap, for example, arrives AFTER the corner's video_window and without
  // this guard would re-expand the plane to full screen with the frame down
  // there.
  if (mini) { PlrRect o = miniDest();
              video_window((int)(o.x + 0.5f), (int)(o.y + 0.5f),
                           (int)(o.w + 0.5f), (int)(o.h + 0.5f));
              return; }

  // INHERITED VALUE. `aspecto` is saved per device, but a copied file — or a
  // mode that existed in an earlier version — can bring a mode this TV doesn't
  // honor. Falling back to ORIGINAL is better than stretching the image:
  // stretching changes the proportion of the people on screen and nobody asked
  // for that.
  if (!video_crop_source() && modeNeedsCrop(aspect))
    aspect = PLR_ASP_ORIGINAL;

  r = aspectRect(aspect);
  d = aspectVisible(aspect);
  if (d.w < 1.0f || d.h < 1.0f || r.w < 1.0f || r.h < 1.0f) return;

  qw = (float)video_width();
  qh = (float)video_height();
  // Without the frame's dimensions you can't talk in source coordinates. Falls
  // back to the old path, which serves the no-crop case — the only one where it
  // works. As soon as videoInfo arrives, applyAspect runs again.
  if (qw < 2.0f || qh < 2.0f) {
    PlrRect o = destWithIndent(d);
    video_window((int)(o.x + 0.5f), (int)(o.y + 0.5f),
                 (int)(o.w + 0.5f), (int)(o.h + 0.5f));
    return;
  }

  // Which slice of the frame falls inside the destination: the whole frame maps
  // onto the virtual rectangle `r`, so the slice is the rule of three of `d`
  // inside `r`.
  sx = (int)((d.x - r.x) / r.w * qw + 0.5f);
  sy = (int)((d.y - r.y) / r.h * qh + 0.5f);
  sw = (int)(d.w / r.w * qw + 0.5f);
  sh = (int)(d.h / r.h * qh + 0.5f);
  // Even: the scaler works in 4:2:0 and an odd origin or size in chroma gives
  // half a pixel of color shift at the crop edge.
  sx &= ~1; sy &= ~1; sw &= ~1; sh &= ~1;
  if (sx < 0) sx = 0;
  if (sy < 0) sy = 0;
  if (sx + sw > (int)qw) sw = (int)qw - sx;
  if (sy + sh > (int)qh) sh = (int)qh - sy;

  // The SOURCE comes from the whole `d` and the DESTINATION is the shrunk one:
  // it's the same content, smaller. Computing the source from the
  // already-shrunk rectangle would squeeze the image, because the shrink would
  // change the rule of three without changing the frame.
  { PlrRect o = destWithIndent(d);
    video_window_source(sx, sy, sw, sh,
                       (int)(o.x + 0.5f), (int)(o.y + 0.5f),
                       (int)(o.w + 0.5f), (int)(o.h + 0.5f)); }
}

void player_aspect_set(int mode) {
  if (mode < 0 || mode >= PLR_ASP_N) mode = PLR_ASP_ORIGINAL;
  aspect = mode;
  prefsWrite();
  applyAspect();
}

// DOES THE MODE NEED TO CROP? Depends on the mode AND the frame.
//
// "Fit Width" on a 2.39:1 movie fits the whole screen and crops nothing; the
// same mode with a 4:3 overflows the height and becomes a crop. That's why the
// question is asked with the rectangle ALREADY computed, and not by a list of
// modes.
static int modeNeedsCrop(int mode) {
  PlrRect r = aspectRect(mode);
  return r.x < -0.5f || r.y < -0.5f ||
         r.x + r.w > NV_SCREEN_W + 0.5f || r.y + r.h > NV_SCREEN_H + 0.5f;
}

// WHERE THE TARGET DOESN'T CROP, THE MODE DOESN'T ENTER THE CYCLE.
//
// Tizen only has fit and stretch (see the note in video.h: the three APIs were
// tested on the TV). Without this guard the button offered the eight modes,
// wrote the mode name on screen and the image either didn't change or stretched
// — the owner saw this as "scale worked but it doesn't seem to be cropping,
// seems to be stretching". Offering two modes that do what they say is better
// than eight in which six lie.
static int modeAvailable(int mode) {
  if (video_crop_source()) return 1;
  return !modeNeedsCrop(mode);
}

void player_toast(const char *text, unsigned ms) {
  if (!text || !*text) return;
  snprintf(toastText, sizeof toastText, "%s", text);
  toastUntil = SDL_GetTicks() + ms;
}

void player_aspect_cycle(void) {
  int m = aspect, i;
  // At most one lap: if nothing else is available, stays where it is instead of
  // spinning forever.
  for (i = 0; i < PLR_ASP_N; i++) {
    m = (m + 1) % PLR_ASP_N;
    if (modeAvailable(m)) break;
  }
  player_aspect_set(m);
  toastText[0] = 0;
  toastUntil = SDL_GetTicks() + PLR_TOAST_MS;
}

// ASPECT RATIO PICKER (Roro, 2026-12-06): the button opens a list instead of
// cycling. The list holds only the modes this target can really draw
// (modeAvailable), in the order of the cycle.
static int aspectList(int *out) {
  int m, n = 0;
  for (m = 0; m < PLR_ASP_N; m++)
    if (m == aspect || modeAvailable(m)) out[n++] = m;
  return n;
}

// The answer about the original language, as soon as there is one.
static void originalStep(void) {
  char lang[8];
  int r;
  if (!lang_original_awaited()) return;
  r = hasFixed ? orig_lang_of(itemFixed.imdb, lang, sizeof lang) : -1;
  if (r) lang_set_original(r > 0 ? lang : "");
}

void player_open(int indexCatalog, const char *url) {
  // The trailer uses the same video plane (LG) — release it before the player
  // loads the source, otherwise the new load steps on the trailer's mediaId.
  trailer_close();
  // A film in the corner ends here, with its position saved, before anything of
  // the new session takes its place.
  if (mini && !channelSession) {
    int w = wantsMini, g = miniGuide;
    player_end();
    wantsMini = w; miniGuide = g;
  }
  int staysMini = wantsMini; wantsMini = 0;
  // The page the play came from fades out over the cover, which has the same
  // picture and logo in the same places, or over the opening screen of a channel
  // and of the other layout. Before anything here changes state.
  int fromPage = !is_open && !staysMini && app_snap_screen();
  wasLoading = 0;
  int n = cat_n(); if (n < 1) n = 1;
  idx = ((indexCatalog % n) + n) % n;
  is_open = 1; leaving = 0; askedQuit = 0; barFocus = 0;
  // New title: a scrub in progress from the previous one would send the old
  // position to the new pipeline as soon as the silence expired.
  scrubbing = 0; scrubSteps = 0; scrubWasPlaying = 0;
  previewUntil = 0; previewSec = 0.0f; deltaUntil = 0; seekGrows = 0.0f;
  seekr_close();
  shrinks = 1.0f; shrinksTarget = 0.0f; shrinksT = 0.0f; shrinksEm = 0;
  posplay_close();   // new title, previous one's panel no longer applies
  pgSince = 0;
  epgIdx = -1;
  // A live channel has no per-title rating: the "cs:channel:..." id doesn't
  // exist in the parental database and asking would only waste a request.
  { const CatItem *ci = cat_item(idx);
    // The COPY is made HERE, at the only moment the index is known to be the
    // requested title's. See item().
    if (ci) { itemFixed = *ci; hasFixed = 1; } else hasFixed = 0;
    hero_art_logo_session_start(hasFixed ? &itemFixed : NULL);
    channelSession = ci && (!strcmp(ci->kind, "channel") || !strcmp(ci->kind, "tv"));
    if (channelSession) itemChannel = *ci;
    // WHAT IS THIS TITLE'S ORIGINAL LANGUAGE. The "Original" choice in Settings
    // resolves to this. Asked for here, by title, and not read from the page:
    // Resume opens page and player in the same frame, when the page knows
    // nothing yet. Until the answer comes the choice waits (originalStep).
    lang_set_original("");
    if (ci && !channelSession) {
      orig_lang_request(ci->imdb, !strcmp(ci->kind, "series"), ci->tmdb);
      lang_original_wait(); originalStep();
    }
    // Only CH+/- made inside the PiP (player_keep_mini) keeps the thumbnail on
    // change — the old stream stays on air until the new source arrives through
    // the usual flow. Any other open (OK in the guide, movie, series) returns
    // to full screen and stops the corner video.
    if (staysMini && channelSession) { mini = 1; is_open = 0; }
    else if (mini || staysMini) { mini = 0; miniGuide = 0; video_stop(); }
    else miniGuide = 0;
    janActive = 0; cnPhase = CN_STILL; cnK = 1.0f; cnAtFull = 1;
    notifyShellIsOpen(is_open);
    if (ci && ci->imdb[0] && !channelSession) parental_request(ci->imdb);
    // The EPG grid starts downloading right away: the OSD's "now/next" banner
    // and the guide overlay depend on it. Idempotent.
    if (channelSession) { epg_start(); guide_load(); } }
  is_playing = 1; visible = 1; anim = 0.0f; entry = coverOn() || fromPage ? 1.0f : 0.0f; soBar = 0; full = 1.0f;
  coverShot = 0; coverA = 1.0f; coverLine = 0.0f; coverSince = 0;
  pedSource = pedSources = errorSource = pedTracks = pedNextT = pedNextE = pedNextSource = 0; startImage = 0;
  errorTitle[0] = errorHint[0] = 0;
  pedGuide = pedZap = 0;
  resumedApplied=0; noResumed=0;
  seenPos = seenDur = comeBack = toldPos = 0.0; toldFinished = 0;
  wantsPlay = 1; away = 0; rescuedAt = playAskedAt = landsUntil = 0;
  video_recover_by_app(0);
  button = buttonTransport = PLR_PLAY;
  moreActions = statsVisible = 0;
  panelSide = PNL_NONE; sheetIsOpen = sheetPaused = 0; endSince = 0; endHandled = 0;
  deck_reset(); film_light_reset(); deckStays = 0;
  memset(focusB, 0, sizeof focusB);
  posSec = 0.0f;
  lastInput = SDL_GetTicks();
  waitingSource = (url == NULL);
  // The external subtitle belongs to the session that ended, not this one.
  tracks_restart();
  // The aspect mode is the DEVICE's, not the session's: re-reading here is what
  // makes "Cinema zoom" keep applying on the next movie, as on the web.
  prefsRead();
  // The delay is only this playback's: neither another title nor another
  // episode should inherit the sync. The native pipeline keeps a copy of the
  // style.
  resetDelaySubtitle();
  toastUntil = 0; toastText[0] = 0; warnedAudio = 0; waitNote[0] = 0;
  // A show that was left alone for weeks: the source loads, but waits for the card.
  recap_open(idx); recapHeld = recap_holds(); video_hold(recapHeld);
  withVideo = (url && *url && video_play(url));
  applyAspect();

  const CatItem *c = item();
  float d = c ? durationOfMeta(c->meta) : 0.0f;
  durationSec = d > 1.0f ? d : PLR_DUR_DEFAULT;

  memset(&watchSession,0,sizeof watchSession);watchSession.profile=profiles_active();watchSession.percent=-1;
  watchSavedAt=SDL_GetTicks();watchPlaying=0;
  if(c&&!channelSession) {
    prog_content_id(watchSession.contentId,sizeof watchSession.contentId,c->imdb,NULL,NULL);
    snprintf(watchSession.kind,sizeof watchSession.kind,"%s",c->kind);
    snprintf(watchSession.title_text,sizeof watchSession.title_text,"%s",c->title_text);
    snprintf(watchSession.poster,sizeof watchSession.poster,"%s",c->poster);
    snprintf(watchSession.backdrop,sizeof watchSession.backdrop,"%s",c->backdrop);
    snprintf(watchSession.logo,sizeof watchSession.logo,"%s",c->logo);
  }

  // Episode identity is independent of focus in the navigation panel.
  //
  // HERE THE EPISODE ISN'T FINAL YET, and that's why this call can't discard
  // the source list (issue #101): what comes in is the item's progress
  // ("Continue watching"), and whoever opened says the real episode on the next
  // line (episodeOfDetail / cwTocar / player_set_episode in app.c). Without
  // this lock, playing E6 with progress on E5 would throw away the search the
  // detail page had already done for E6 — correct in the result, and a few
  // seconds of "opening source" charged for nothing.
  //
  // Nothing is left uncovered: app.c checks the list's owner
  // (stream_list_of_target) before playing and redoes the search if it's for
  // another target.
  openingSession = 1;
  player_set_episode(c ? c->season : 0, c ? c->episode2 : 0);
  openingSession = 0;
  if (url && *url && !withVideo) errorNoVideo();
}

int player_is_open(void)    { return is_open; }
int player_wants_quit(void) { return askedQuit; }

// SUBTITLE LOOKUP WAITS FOR THE MOVIE HASH (osdbhash.c), at most a few
// seconds: with videoHash/videoSize the subtitle addons can return the files
// made for this exact release, which are already in sync.
#define PLR_HASH_MS 4500u
static int subPedPending;
static char subPedId[96], subPedKind[16], subPedFile[512], subPedHash[64];
static unsigned long long subPedSize;
static Uint32 subPedUntil;
static void requestSubtitles(const char *hash, unsigned long long size) {
  subPedPending = 0;
  addons_fetch_subtitles_source(subPedId, subPedKind, subPedFile, hash, (uint64_t)size);
}
static void subtitlesPending(void) {
  char h[17];
  unsigned long long size = 0;
  int r;
  if (!subPedPending) return;
  r = osdb_hash_ready(h, &size);
  if (r == 1) requestSubtitles(h, size);
  else if (r < 0 || (Sint32)(SDL_GetTicks() - subPedUntil) >= 0) requestSubtitles(subPedHash, subPedSize);
}

// The add-ons are about to be asked again, with the file's own hash: what their
// first list holds is not the last word.
int player_subtitles_pending(void) { return subPedPending; }

// AUDIO THE TV CAN'T PLAY (uMS errorCode 200, log 1545): the video goes on mute, and without
// a word the person had no way to know it was the source and not the volume. It has to stay
// that way for a moment: with TrueHD first in the file the TV reports it and then starts the
// next track. app.c goes on to another source or says it (refuseSilent), once per source.
static Uint32 silentSince;
int player_silent(void) {
  Uint32 now = SDL_GetTicks();
  if (!is_open || !withVideo || warnedAudio || !video_silent()) { silentSince = 0; return 0; }
  if (!silentSince) silentSince = now ? now : 1;
  if (now - silentSince < 2500u) return 0;
  warnedAudio = 1;
  return 1;
}
// HOW THE SOURCE KEEPS UP (stall_watch.h), once each: STALL_TOO_OFTEN or STALL_SMOOTH, with
// the file's average in kbps (0 = not known). The start and every jump load a while, in any
// film: the first seconds after them don't count.
#define PLR_SETTLES_MS 8000u
static StallWatch stalls;
static Uint32 unsettledAt;
static void stallsRestart(void) { stall_reset(&stalls); unsettledAt = SDL_GetTicks(); }
int player_keeps_up(int *kbps) {
  Uint32 now = SDL_GetTicks();
  const Stream *s = stream_item(stream_current());
  double sec = withVideo ? fmax(video_duration(), runtimeMin() * 60.0) : 0.0;
  int moving = is_open && withVideo && video_ready() && !channelSession && !away && is_playing && !scrubbing &&
               !video_seeking() && !landsUntil && !video_finished() && !recap_holds();
  if (!moving) unsettledAt = now;
  *kbps = s && s->sizeMB > 0 && sec > 60.0 ? (int)(s->sizeMB * 8388.608 / sec) : 0;
  return stall_step(&stalls, now, moving && now - unsettledAt > PLR_SETTLES_MS, video_buffering_ms() > 0);
}

static void playSource(const char *url) {
  const Stream *s=stream_item(stream_current());
  const CatItem *c=hasFixed?&itemFixed:cat_item(idxCurrent());
  subPedPending = 0;
  if(c && !ehChannel()) {
    if(epT>0 && epE>0)snprintf(subPedId,sizeof subPedId,"%s:%d:%d",cat_id_source(c),epT,epE);
    else snprintf(subPedId,sizeof subPedId,"%s",cat_id_source(c));
    snprintf(subPedKind,sizeof subPedKind,"%s",epT>0?"series":"movie");
    snprintf(subPedFile,sizeof subPedFile,"%s",s?s->file:"");
    snprintf(subPedHash,sizeof subPedHash,"%s",s?s->videoHash:"");
    subPedSize=s?s->videoSize:0;
    if(s && !s->videoHash[0] && url && (!strncmp(url,"http://",7) || !strncmp(url,"https://",8))) {
      osdb_hash_start(url, s->headers);
      subPedPending = 1; subPedUntil = SDL_GetTicks() + PLR_HASH_MS;
    } else requestSubtitles(subPedHash, subPedSize);
  }
  warnedAudio = 0; stallsRestart();
  withVideo = video_play(url);
  if (!withVideo) errorNoVideo();
  // In PiP the new source redraws the same corner — applyAspect's full-screen
  // destination only applies with the screen open.
  if (mini) { PlrRect r = miniDest();
              video_window((int)(r.x + 0.5f), (int)(r.y + 0.5f),
                           (int)(r.w + 0.5f), (int)(r.h + 0.5f)); }
  else applyAspect();
}
// Only after loadCompleted. Before that the pipeline hasn't put anything on the
// hardware plane yet, and punching the surface early swapped the art for a
// BLACK rectangle while the stream opened — which was the "click play and it
// goes black".
void player_set_source(const char *url) {
  if ((!is_open && !mini) || !url || !*url) return;
  waitingSource = 0;
  errorSource = 0;
  if (withVideo && !channelSession) tracks_new_source();   // not the first one
  if (!channelSession && seenPos >= 1.0) { comeBack = resumeFrom(seenPos); resumedApplied = 0; }
  watchPlaying = 0;
  playSource(url);
}

// Consome o pedido de abrir a folha de faixas: quem le, zera.
int  player_asked_tracks(void) { int v = pedTracks; pedTracks = 0; return v; }
// The queued title picked in the Up next panel (its IMDb id), once.
int  player_asked_queue(char *imdb, size_t n) {
  if (!pedQueue[0]) return 0;
  snprintf(imdb, n, "%s", pedQueue); pedQueue[0] = 0; return 1;
}

int  player_with_video(void) { return withVideo && video_ready(); }

// The stream is opening: there's video requested, but no image yet.
int  player_loading(void) { return waitingSource || (withVideo && !video_ready()) || recap_holds(); }
// The source is there and stands still behind the "Where were we?" card.
int  player_held(void) { return recap_holds() && !waitingSource && withVideo && video_ready(); }
int  player_controls_visible(void) { return visible; }
int  player_panel_is_open(void) { return panelSide != PNL_NONE; }
// What BACK does with the controls up. While the source is still loading BACK
// leaves at once instead, so tests that sit in that state call this directly.
static void finishJump(void);
void player_hide_controls(void) {
  if (scrubbing) finishJump();
  barFocus = 0; skipFocus = 0; soBar = 0; visible = 0;
  lastInput = SDL_GetTicks();
}
int   player_focus_in_bar(void) { return barFocus; }
int   player_so_bar(void) { return soBar && visible; }
float player_pos_sec(void) { return posSec; }
double player_pos_subtitle_sec(void) { return posSubtitle(); }

// WHERE THIS SESSION IS, TO EVERYONE WHO KEEPS IT: Home, Trakt, Simkl, the account and the
// watched checks. On the way out, and when another app takes the screen: the system may
// close this one there without another word.
static void tellPlace(double pos, double dur) {
  // A CHANNEL doesn't save progress: a live broadcast has no "where it
  // stopped" — saving posSec against the fallback duration would put "Globo
  // 68%" in Continue watching, which is exactly what can't happen. THE END IS
  // THE SAME FOR BOTH SIDES OF THE HOUSE — issue #100.
  //
  // It was `posSec >= durationSec - 60`: only the last 60 s rounded to the
  // end, and only with rounding does trakt.c send /scrobble/stop (it requires
  // >= 90%; below that it becomes /scrobble/pause, which marks nothing). But
  // the "next episode" card declares the episode finished 120 s before the
  // end, or at the credits marker — and on an 18 min episode that gives
  // 88.9%. Whoever accepted the next episode the APP ITSELF offered came out
  // below 90% and nothing was marked: report #100, "I have to mark it by
  // hand".
  //
  // Now there's a single number, and it's the card's (player_rule_finished).
  // The two marker sources are read in the same order as offerNext: the
  // Matroska chapter describes THIS copy, TheIntroDB describes the release.
  double cred = video_credits();
  int finished, nearEnd = pos >= dur * 0.75;
  if (cred <= 1.0) cred = intro_credits_sec();
  finished = player_rule_finished(pos, dur, cred);
  if (finished) pos = dur;
  // By the title's CURRENT index, not the stored one: after a republish the
  // stored one saves progress on the wrong title.
  int would = idxCurrent();
  const CatItem *ci = item();
  home_register_ret(would, pos, dur);
  // THE LOCAL RECORD SAYS THE SAME. watchCheckpoint left it at the credits: a film left
  // there was finished for Trakt and "5 min left" on its own page. Not in a clip of three
  // minutes, where the rule's two last ones are nearly all of it.
  // Asked again before the check is set below: when it opened, what was watched may not have
  // been known yet.
  if (finished && !toldFinished && ci && epT > 0 && epE > 0 && watched_ep_state(cat_id_source(ci), epT, epE) == 1)
    watchSession.again = 1;
  if (finished && nearEnd && watchSession.contentId[0] && watchSession.profile == profiles_active()) {
    watchSession.posSec = watchSession.durSec = dur; watchSession.percent = -1;
    if (prog_write_log_local(&watchSession)) cat_reapply_progress();
  }
  // And also to Trakt, which is where "continue watching" comes from: saving
  // only here would leave this app disagreeing with the owner's other
  // devices.
  if (ci && ci->imdb[0]) {
    char id[64];
    if (epT > 0 && epE > 0) snprintf(id, sizeof id, "%s:%d:%d", cat_id_source(ci), epT, epE);
    else snprintf(id, sizeof id, "%s", cat_id_source(ci));
    // Once is enough for a film that ended while the app was away and is closed later.
    if (!finished || !toldFinished) trakt_mark(id, pos, dur);
    toldPos = pos; toldFinished = finished;
    // THE CHECK IN THE LIST, LOCALLY AND NOW — the other half of #100.
    //
    // The report is precise: "shows the progress bar but doesn't get the
    // check". They're two different pieces of data and the player only wrote
    // ONE. The bar comes from cat_save_progress_ep, just above; the check
    // comes from vistoep, and until here NOTHING in the player touched that
    // map — it was only filled by reading /shows/<id>/progress/watched, which
    // happens when opening the detail page. That is: even with Trakt
    // accepting the scrobble, the check only appeared on the next visit.
    //
    // Optimistic on purpose, as the sheet's manual gesture already is ("the
    // LOCAL effect already happened before the thread is born", episodes.c):
    // the next Trakt read corrects it if the server refused.
    // FINISHED ALSO MEANS "WATCHED" ON SIMKL AND THE ACCOUNT, and only when
    // finished:
    // an episode dropped at 0.8% produces `[trakt] pause ... 0.8%` (scrobble,
    // "stopped here") and can't become history anywhere. Trakt stays out of
    // the mask because the scrobble above already closes the watched there.
    // One request per completion, and only when the local check didn't exist
    // yet — rewatching an already watched episode doesn't rewrite history.
    if (finished) {
      int dest = watched_dests() & ~WATCHED_TRAKT;
      if (epT > 0 && epE > 0) {
        if (watched_ep_state(cat_id_source(ci), epT, epE) != 1) {
          WatchedPair pair = { (short)epT, (short)epE };
          watched_episodes(cat_id_source(ci), "series", &pair, 1, 1, dest);
        }
      } else if (strcmp(ci->kind, "series")) {
        watched_title(ci->imdb, ci->kind, NULL, 0, 1, dest);
        cat_item_set_watched(ci, 1);   // its page says so at once, as the episodes' checks do
      }
    }
    if (finished && epT > 0 && epE > 0) watched_ep_set(cat_id_source(ci), epT, epE, 1);
    // And to the ACCOUNT. Trakt and account are two different destinations:
    // not every user turns on Trakt, and the official app's progress comes
    // from the account.
    sync_dirty_progress();
  }
}

void player_end(void) {
  watchCheckpoint(1);
  away = 0;
  previewUntil = 0;
  seekr_close(); scene_cast_reset();
  // Save BEFORE stopping: video_stop flushes the pipeline and the position goes
  // with it. A title almost at the end counts as fully watched — going back to
  // a card showing "2 min left" that actually ended is worse than rounding. AN
  // ERROR CLIP IS NOT PROGRESS. On 17/09 Debridio's scraper went down and
  // started answering 302 to https://static.debridio.com/scraperV2/500.mp4 — a
  // 26 KB mp4, 1280x720, 30 s and ZERO audio tracks. They have one clip per
  // error code (400/401/403/404/429/500), so this isn't an accident of
  // a single provider: it's how the whole family signals failure.
  //
  // webOS loads that file without complaint — loadCompleted, playing, all "No
  // Error" — and the clip ends in 30 s. The app read that as "the episode
  // ended" and sent /scrobble/stop with 100%: THREE of the owner's episodes
  // were marked as watched on the real Trakt without anyone having watched
  // anything.
  //
  // The threshold is by duration because it's the only signal that arrives here
  // without depending on the provider. Two minutes discard nothing this catalog
  // plays: movies and series episodes. A live channel already leaves through
  // ehChannel() just below, and its duration isn't even comparable.
  const int neverSeen = recap_holds();      // left from the "Where were we?" card
  // With the source dead, or loading again, the place is the last one that was seen.
  const int live = withVideo && video_ready() && video_duration() >= 60.0 && comeBack <= 0.0 && !lengthOff();
  if (!neverSeen && withVideo && video_ready() && durationSec > 1.0f && durationSec < 120.0f &&
      !ehChannel()) {
    printf("[player] %.0f s stream: too short to be the title, "
           "progress NOT saved (provider error clip?)\n", durationSec);
    fflush(stdout);
  }
  if (!neverSeen && !ehChannel() && (live || (seenPos >= 1.0 && seenDur >= 60.0))) {
    tellPlace(live ? posSec : seenPos, live ? durationSec : seenDur);
    // The "Continue watching" row was only rebuilt in the full discovery cycle
    // (issue #38): without this the finished title stayed in it and the one
    // just started didn't enter until the next round.
    desc_redo_resume();
  }
  // HOW MUCH EACH STEP OF THE EXIT COSTS, and why this is a measurement and not
  // a fix.
  //
  // The report is "I leave the movie and it freezes", on Tizen. Two hypotheses
  // fell before
  // becoming code: trakt_mark already runs on its own detached thread (blocks
  // nothing), and local progress only touches memory and a short file. What's
  // left on the drawing thread is tearing down AVPlay — p.stop() followed by
  // p.close(), synchronous, and `webapis.avplay` only exists on the main
  // thread, so there's nowhere to move it.
  //
  // If those milliseconds are thousands, the answer isn't "take it off the main
  // thread" (impossible): it's the screen SAYING it's leaving instead of
  // looking frozen. Measure before choosing.
  { Uint32 t0 = SDL_GetTicks(), tv;
    if (withVideo) video_stop();
    video_recover_by_app(0);
    seenPos = seenDur = comeBack = 0.0;
    recap_close(); recapHeld = 0; video_hold(0);
    tv = SDL_GetTicks();
    // A film that ends by itself does not wait for its panels to be closed, and
    // one left behind took the keys of the page underneath.
    tracks_close();
    pause_screen_close();
    episodes_close();
    deck_reset(); deckStays = 0;
    intro_disable(); introIdx=introT=introE=-1;
    // Invalidates requests from the closed selection before opening another
    // session.
    subtitle_engine_reset();
    subtitle_disable();
    printf("[player] exit: video_stop %u ms, rest %u ms\n",
           (unsigned)(tv - t0), (unsigned)(SDL_GetTicks() - tv));
    fflush(stdout); }
  withVideo = 0; waitingSource = 0; is_open = 0; leaving = 0; askedQuit = 0;
  if (mini && !miniGuide && !channelSession && !miniCovered && cnPhase != CN_MOVED &&
      cnCover < 0.5f && !cnAtFull && !anim_policy_reduced) { cnGone = 1.0f; cnGoneAt = cnAt; }
  mini = 0; wantsMini = 0; miniGuide = 0; janActive = 0; miniEnded = 0; cnPhase = CN_STILL;
  cnEnd = 0; darkK = 0.0f;
  notifyShellIsOpen(0);
  // BOTH clocks, and not just the first frame's. `pgSince` surviving the close
  // would make the next playback think the notice window had already run — the
  // notice simply wouldn't come in, with nothing in the log saying why. See the
  // note in the parental guide drawing.
  startImage = 0; pgSince = 0;
}

// LIVE CHANNEL MINI-PLAYER (PiP).
//
// Leaving a channel for Home doesn't need to kill the broadcast: the video
// plane accepts any destination rectangle (video_window), so "leaving" shrinks
// the destination to a corner and the drawing punches the surface there — the
// decode, which was the real cost, stays exactly the same, and returning to
// full screen is instant because the stream never stopped. Only channels go in:
// a movie in the corner has progress, episode and end to take care of; a live
// channel loses nothing.
#define PLR_PIP_W  460.0f
#define PLR_PIP_H  259.0f
#define PLR_PIP_X  (NV_SCREEN_W - PLR_PIP_W - 56.0f)
#define PLR_PIP_Y  (NV_SCREEN_H - PLR_PIP_H - 96.0f)
// 2.0: on the pages with one row at the bottom the corner is the top one, under
// the clock, where there is only picture (player_mini_place).
#define PLR_PIP_TOP_X (1820.0f - PLR_PIP_W)
#define PLR_PIP_TOP_Y 128.0f
//
// A FILM OR AN EPISODE goes to the corner too (2.0, Settings > Playback > "Keep
// playing in a corner"). What the channel did not have to take care of is in
// miniFilmStep: the position keeps being saved, and the end closes the corner the
// same way the end of the video closes the player. Paused, finished or still
// opening, Back leaves as it always did.

// The thumbnail destination: the box is 16:9 and the frame's aspect is
// respected INSIDE it — a 4:3 channel letterboxes in the box instead of
// stretching.
static PlrRect miniGuideBox = { 1040.0f, 108.0f, 800.0f, 450.0f };
static PlrRect miniDest(void) {
  PlrRect o = { PLR_PIP_X, PLR_PIP_Y, PLR_PIP_W, PLR_PIP_H };
  if (miniTop) { o.x = PLR_PIP_TOP_X; o.y = PLR_PIP_TOP_Y; }
  if (miniGuide) o = miniGuideBox;
  float vw = (float)video_width(), vh = (float)video_height();
  if (vw > 1.0f && vh > 1.0f) {
    float ca = vw / vh, ba = o.w / o.h;
    if (ca > ba) { float h = o.w / ca; o.y += (o.h - h) * 0.5f; o.h = h; }
    else         { float w = o.h * ca; o.x += (o.w - w) * 0.5f; o.w = w; }
  }
  return o;
}

int  player_minimizable(void) { return channelSession && withVideo; }
int  player_film_minimizable(void) {
  double cred;
  if (channelSession || mini || !settings_corner() || !withVideo || !video_ready() || errorSource ||
      !video_playing() || video_finished() || durationSec < 120.0f) return 0;
  cred = video_credits();
  if (cred <= 1.0) cred = intro_credits_sec();
  return !player_rule_finished(posSec, durationSec, cred);
}
int  player_mini_active(void)  { return mini; }
int  player_mini_film(void)    { return mini && !channelSession; }
int  player_mini_ended(void)   { int v = miniEnded; miniEnded = 0; return v && mini; }
void player_mini_cover(int yes) { miniCovered = yes; }
void player_mini_focus(int yes) { miniFocusTo = yes ? 1.0f : 0.0f; }
void player_keep_mini(void) { wantsMini = 1; }
void player_mini_toggle(void) { if (mini && !channelSession) { togglePlaying(); watchCheckpoint(1); } }
int  player_mini_is(const char *imdb, int season, int episode2) {
  return player_mini_film() && imdb && hasFixed && !strcmp(itemFixed.imdb, imdb) &&
         (strcmp(itemFixed.kind, "series") || (season == epT && episode2 == epE));
}

static void windowAnimate(PlrRect of, PlrRect to);
static void windowSend(PlrRect r);
static PlrRect screenFull(void);

static void cornerStart(int toFull) {
  cnToFull = toFull;
  cnWaited = 0; cnRefused = txt_refused;
  if (anim_policy_reduced) {
    cnPhase = CN_STILL; cnK = 1.0f; cnAtFull = toFull;
    if (!toFull) { cnAt = miniDest(); windowSend(cnAt); }
    return;
  }
  // The way back before the plane had moved: just open again.
  if (cnPhase == CN_CLOSE && cnAtFull == toFull) cnPhase = CN_OPEN;
  else cnPhase = CN_CLOSE;
}
static void cornerMove(Uint32 now, float dt) {
  float ms = dt * 1000.0f;
  if (ms > 33.0f) ms = 33.0f;
  if (cnGone > 0.0f) cnGone = anim_clamp(cnGone - ms / CN_OPEN_MS, 0.0f, 1.0f);
  cnCover = anim_policy_reduced ? (float)(miniCovered != 0)
          : anim_clamp(cnCover + (miniCovered || cnEnd ? ms : -ms) / CN_CLOSE_MS, 0.0f, 1.0f);
  (void)now;
  if (cnPhase == CN_STILL) return;
  if (cnToFull) app_snap_hold();
  if (cnPhase == CN_CLOSE) {
    // The page under the video is still rasterizing its text: see drawOver.
    if (cnAtFull && cnK >= 1.0f && cnWaited < 10 && txt_refused != cnRefused) {
      cnWaited++; cnRefused = txt_refused;
      txt_boost_next(8);
      return;
    }
    cnK -= ms / (cnAtFull ? CN_PAGE_MS : CN_CLOSE_MS);
    if (cnK > 0.0f) return;
    cnK = 0.0f; cnPhase = CN_MOVED; cnWaited = 0;
    cnAtFull = cnToFull;
    if (cnToFull) applyAspect();
    else { cnAt = miniDest(); windowSend(cnAt); }
  } else if (cnPhase == CN_MOVED) {
    cnWaited += (int)ms;
    if (cnWaited < CN_MOVE_MS) return;
    // Back to the full screen: from here the photograph of the page fades out.
    if (cnToFull) { cnPhase = CN_STILL; cnK = 1.0f; }
    else cnPhase = CN_OPEN;
  } else {
    cnK += ms / CN_OPEN_MS;
    if (cnK >= 1.0f) { cnK = 1.0f; cnPhase = CN_STILL; }
  }
}
void player_mini_place(int top) {
  if (top == miniTop) return;
  miniTop = top;
  // Already on its way: the place is only read when the plane moves.
  if (mini && !miniGuide && withVideo && (cnPhase == CN_STILL || cnPhase == CN_OPEN || cnPhase == CN_MOVED)) {
    if (channelSession) windowSend(miniDest());
    else cornerStart(0);
  }
}

// Every frame with a film in the corner.
static void miniFilmStep(Uint32 now) {
  double d = video_duration();
  int playing;
  { int r = player_rescue();
    if (r > 0) return;
    if (r < 0 || video_failed()) { miniEnded = 1; return; } }
  if (!video_active()) return;
  if (d > 1.0) durationSec = (float)d;
  resumeStep(d);
  if (resumedApplied || noResumed) posSec = (float)video_pos();
  playing = is_playing = video_playing();
  if (video_ready()) { watchCheckpoint(watchPlaying && !playing); watchPlaying = playing; }
  if (video_ready() && video_finished()) {
    if (!endSince) endSince = now ? now : 1;
    else if (now - endSince > 1200u) miniEnded = 1;
  } else endSince = 0;
  if (sleep_won(now)) miniEnded = 1;
}

void player_minimize(void) {
  PlrRect r;
  if (player_film_minimizable()) {
    watchCheckpoint(1);
    mini = 1; miniEnded = 0; askedQuit = 0; visible = 0; is_open = 0; leaving = 0; endSince = 0;
    coverA = 0.0f; miniHint = 0.0f; miniFocus = miniFocusTo = 0.0f;
    shrinks = 1.0f; shrinksT = shrinksTarget = 0.0f;
    notifyShellIsOpen(0);
    pause_screen_close(); episodes_close(); posplay_close();   // Seekr's thumbnails stay: it may come back
    // Back again before the photograph of the page was gone: go on from there.
    if (cnPhase == CN_STILL) { cnAtFull = 1; cnK = app_snap_progress(); }
    cnCover = 0.0f; cnGone = 0.0f; cnEnd = 0;
    cornerStart(0);
    return;
  }
  if (!player_minimizable()) { player_end(); return; }
  mini = 1; askedQuit = 0; visible = 0;
  pause_screen_close(); episodes_close(); posplay_close();
  r = miniDest();
  video_window((int)(r.x + 0.5f), (int)(r.y + 0.5f),
               (int)(r.w + 0.5f), (int)(r.h + 0.5f));
}

// Full screen "contain" by the frame's aspect: the end of the grow animation.
// The real aspect mode (zoom, crop) comes in on the last step, via applyAspect.
static PlrRect screenFull(void) {
  PlrRect o = { 0.0f, 0.0f, NV_SCREEN_W, NV_SCREEN_H };
  float q = aspectFrame(), t = NV_SCREEN_W / NV_SCREEN_H;
  if (q > t + 0.01f) { o.h = NV_SCREEN_W / q; o.y = (NV_SCREEN_H - o.h) * 0.5f; }
  else if (q < t - 0.01f) { o.w = NV_SCREEN_H * q; o.x = (NV_SCREEN_W - o.w) * 0.5f; }
  return o;
}
static void windowSend(PlrRect r) {
  video_window((int)(r.x + 0.5f), (int)(r.y + 0.5f), (int)(r.w + 0.5f), (int)(r.h + 0.5f));
}
static void windowAnimate(PlrRect of, PlrRect to) {
  janOf = of; janTo = to; janNow = of; janT = 0.0f; janEm = 0; janActive = 1;
}
// One step per PLR_ENC_MS. Ease-out curve (1-(1-t)^3): starts fast and settles
// slowly, which reads as "the video came forward".
static void windowStep(Uint32 now) {
  float k, u;
  if (!janActive || now < janEm) return;
  janT += 1.0f / (float)PLR_ENC_STEPS;
  if (janT > 1.0f) janT = 1.0f;
  u = 1.0f - janT; k = 1.0f - u * u * u;
  janNow.x = janOf.x + (janTo.x - janOf.x) * k;
  janNow.y = janOf.y + (janTo.y - janOf.y) * k;
  janNow.w = janOf.w + (janTo.w - janOf.w) * k;
  janNow.h = janOf.h + (janTo.h - janOf.h) * k;
  janEm = now + PLR_ENC_MS;
  if (janT >= 1.0f) {
    janActive = 0;
    if (mini) windowSend(miniDest());
    else applyAspect();
  } else windowSend(janNow);
}

int player_window_animating(float *x, float *y, float *w, float *h) {
  if (!janActive) return 0;
  if (x) *x = janNow.x;
  if (y) *y = janNow.y;
  if (w) *w = janNow.w;
  if (h) *h = janNow.h;
  return 1;
}

void player_mini_no_guide(float x, float y, float w, float h) {
  PlrRect of = miniDest();
  int wasCorner = mini && !miniGuide;
  miniGuideBox = (PlrRect){ x, y, w, h };
  miniGuide = 1;
  // A corner PiP that becomes the guide preview slides from the corner to the
  // preview.
  if (wasCorner && withVideo) windowAnimate(of, miniDest());
}
int  player_mini_no_guide_active(void) { return mini && miniGuide; }

void player_minimize_to_guide(float x, float y, float w, float h) {
  PlrRect of;
  if (!player_minimizable()) { player_end(); return; }
  of = screenFull();
  miniGuideBox = (PlrRect){ x, y, w, h };
  miniGuide = 1;
  mini = 1; askedQuit = 0; visible = 0; is_open = 0; leaving = 0;
  notifyShellIsOpen(0);
  pause_screen_close(); episodes_close(); posplay_close();
  windowAnimate(of, miniDest());
}

void player_restore(void) {
  if (!mini) return;
  miniFocus = miniFocusTo = 0.0f; cnEnd = 0;
  if (!channelSession) { hero_art_logo_session_start(hasFixed ? &itemFixed : NULL); miniEnded = 0; }
  if (!channelSession && !miniGuide && withVideo) {
    // The page is photographed, the corner closes on the photograph, and the
    // photograph fades out over the full-screen video.
    int photo = app_snap_screen();
    mini = 0; is_open = 1; leaving = 0; entry = 0.0f;
    visible = 1; soBar = 0; lastInput = SDL_GetTicks();
    notifyShellIsOpen(1);
    // On its way out already, it goes on from there.
    if (cnPhase == CN_STILL) { cnAtFull = 0; cnAt = miniDest(); cnK = 1.0f - cnCover; cnCover = 0.0f; }
    if (photo) cornerStart(1);
    else { cnPhase = CN_STILL; cnK = 1.0f; cnAtFull = 1; applyAspect(); app_snap_black(); }
    return;
  }
  if (miniGuide && withVideo) {
    // From the guide preview to full screen, growing, with the SAME stream: no
    // video_play, no source search.
    PlrRect of = miniDest();
    miniGuide = 0;
    mini = 0; is_open = 1; leaving = 0; entry = 0.0f;
    visible = 1; soBar = 0; lastInput = SDL_GetTicks();
    notifyShellIsOpen(1);
    windowAnimate(of, screenFull());
    return;
  }
  miniGuide = 0;
  mini = 0; is_open = 1; leaving = 0; entry = 0.0f;
  visible = 1; soBar = 0; lastInput = SDL_GetTicks();
  notifyShellIsOpen(1);
  applyAspect();   // returns the full-screen destination to the plane
}

int player_mini_fade_out(void) {
  if (!mini || channelSession || miniGuide || miniCovered || cnPhase != CN_STILL || cnAtFull ||
      anim_policy_reduced) return 0;
  cnEnd = 1;
  return 1;
}
int player_mini_faded(void) { return mini && cnEnd && cnCover >= 1.0f; }

void player_close_mini(void) {
  if (!mini) return;
  // A film has a position to save, and player_end only saves it with the video
  // still there.
  if (!channelSession) { player_end(); return; }
  mini = 0; miniGuide = 0; janActive = 0;
  // withVideo may already be 0 (zap in transit: the new source hasn't arrived)
  // and the old stream would stay on air — stopping is safe even without an
  // active pipeline.
  video_stop();
  player_end();
}

static void pointerMini(int a, int b) { (void)a; (void)b; player_restore(); }
// The episode line for the screen. An episode with no name yet leaves it ending in
// the separator.
static const char *lineEpShown(void) {
  static char t[sizeof lineEp];
  size_t n;
  snprintf(t, sizeof t, "%s", lineEp);
  for (n = strlen(t); n > 0; ) {
    if (t[n - 1] == ' ') t[--n] = 0;
    else if (n > 1 && !strcmp(t + n - 2, "\xc2\xb7")) t[n -= 2] = 0;
    else break;
  }
  return t;
}
// A film or an episode in the corner: what is playing and how far it is, inside
// the frame. The frame takes the accent color while the top bar points at it.
static void drawCornerVideo(GfxRect f, float radius, float open) {
#if defined(NV_MAC_VIDEO)
  (void)f; (void)radius;
  mac_video_draw_alpha(open);
#else
  gfx_hole_fade(f, radius, open);
#endif
}
// Its picture on the screen, and not the cover or an error over it.
static int filmSeen(void) {
  return player_with_video() && !player_loading() && !errorSource && coverSeen() < 0.5f;
}
int player_go_dark(float dt) {
  if (!is_open || anim_policy_reduced || (darkK <= 0.0f && !filmSeen())) return 1;
  darkAsked = 1;
  darkK = anim_clamp(darkK + (dt > 0.033f ? 0.033f : dt) / 0.18f, 0.0f, 1.0f);
  return darkK >= 1.0f;
}
int player_went_dark(void) { return is_open && darkK >= 1.0f; }

// The page fading in over the video that still has the whole screen.
static void drawPageOverVideo(float open) {
  PlrRect r = destWithIndent(aspectVisible(aspect));
  GfxRect f = { r.x, r.y, r.w, r.h };
  // Beside the picture the TV shows black.
  if (f.y > 0.5f) gfx_color((GfxRect){ 0, 0, NV_SCREEN_W, f.y }, 0.0f, 0, 0, 0, open);
  if (f.y + f.h < NV_SCREEN_H - 0.5f)
    gfx_color((GfxRect){ 0, f.y + f.h, NV_SCREEN_W, NV_SCREEN_H - f.y - f.h }, 0.0f, 0, 0, 0, open);
  if (f.x > 0.5f) gfx_color((GfxRect){ 0, f.y, f.x, f.h }, 0.0f, 0, 0, 0, open);
  if (f.x + f.w < NV_SCREEN_W - 0.5f)
    gfx_color((GfxRect){ f.x + f.w, f.y, NV_SCREEN_W - f.x - f.w, f.h }, 0.0f, 0, 0, 0, open);
  if (f.w > 0.0f && f.h > 0.0f) drawCornerVideo(f, 0.0f, open);
}
static void drawMiniFilm(PlrRect r, Uint32 now) {
  static Uint32 last;
  float dt = last && now - last < 200u ? (float)(now - last) / 1000.0f : 0.016f, ar, ag, ab, radius,
        k = anim_smooth(cnK) * (1.0f - anim_smooth(cnCover));
  GfxRect f;
  last = now;
  miniFocus = anim_spring(miniFocus, miniFocusTo, dt, NV_SPRING_FOCUS);
  if (cnPhase != CN_STILL && cnAtFull) { drawPageOverVideo(anim_smooth(cnK)); return; }
  // Behind a sheet the hole stays shut: the video goes on, unseen.
  if (k <= 0.002f) return;
  if (cnPhase != CN_STILL) r = cnAt; else cnAt = r;
  f = (GfxRect){ r.x, r.y, r.w, r.h };
  if (f.w < 2.0f || f.h < 2.0f) return;
  radius = 18.0f / f.h;
  drawCornerVideo(f, radius, k);
  settings_accent(&ar, &ag, &ab);
  gfx_ring(f, radius, 1.5f, 1, 1, 1, 0.28f * k * (1.0f - miniFocus));
  if (miniFocus > 0.01f) gfx_ring_outside(f, radius, 3.0f, 4.0f, ar, ag, ab, miniFocus * k);
  { TxtLine l;
    char t[220];
    float done = durationSec > 1.0f ? anim_clamp(posSec / durationSec, 0.0f, 1.0f) : 0.0f;
    if (lineEp[0]) snprintf(t, sizeof t, "%s  \xc2\xb7  %s", itemFixed.title_text, lineEpShown());
    else snprintf(t, sizeof t, "%s", itemFixed.title_text);
    gfx_color((GfxRect){ f.x, f.y + f.h - 52.0f, f.w, 52.0f }, radius * f.h / 52.0f, 0.02f, 0.02f, 0.03f, 0.66f * k);
    l = txt_line_cut(TXT_CAPTION, t, 246, 247, 252, 255, f.w - 40.0f);
    txt_draw_alpha(l, f.x + 20.0f, f.y + f.h - 44.0f, 0.96f * k);
    gfx_color((GfxRect){ f.x + 20.0f, f.y + f.h - 13.0f, f.w - 40.0f, 4.0f }, 0.5f, 1, 1, 1, 0.26f * k);
    if (done > 0.0f)
      gfx_color((GfxRect){ f.x + 20.0f, f.y + f.h - 13.0f, (f.w - 40.0f) * done, 4.0f }, 0.5f, ar, ag, ab, k); }
  // How to get back to it, only at the beginning, and only where the top bar is one
  // key away. A title page has no bar: there the main button says "Full screen".
  { float a = anim_clamp((8.0f - miniHint) / 0.5f, 0.0f, 1.0f) * k;
    static float in;   // it comes with the page that has the bar
    in = detail_is_open() || !mini ? 0.0f : anim_clamp(in + dt / 0.25f, 0.0f, 1.0f);
    if (a > 0.01f && in > 0.0f) {
      miniHint += dt;
      a *= anim_smooth(in);
      TxtLine l = txt_line_cut(TXT_MINI, i18n("Full screen: up, then the play button"), 220, 222, 229, 255, f.w - 30.0f);
      GfxRect q = { f.x + (f.w - l.w - 32.0f) * 0.5f, f.y + f.h + 12.0f, l.w + 32.0f, l.h + 16.0f };
      if (!miniTop) q.y = f.y - q.h - 12.0f;
      gfx_color(q, 0.5f, 0.02f, 0.02f, 0.03f, 0.74f * a);
      txt_draw_alpha(l, q.x + 16.0f, q.y + 8.0f, a);
    } }
  if (mini) pointer_target(f.x, f.y, f.w, f.h, NULL, pointerMini, 0, 0);
}

// The PiP on top of any screen: the hole opens the surface to the video plane,
// the ring becomes a frame and the channel tag draws INSIDE the hole — the
// blend's alpha adds up there, so the strip darkens over the image without
// covering it (same property the controls veil uses). The destination is resent
// only when it changes: each call to the plane is a message to the ACB, and the
// frame's real aspect can arrive seconds after the thumbnail opens.
void player_mini_draw(Uint32 now) {
  static float lx = -1.0f, ly, lw, lh;
  PlrRect r; GfxRect f;
  float fr, fg, fb;
  { float k = !is_open ? 0.0f : leaving ? leaveK : darkK;
    if (k > 0.0f) gfx_color((GfxRect){ 0, 0, NV_SCREEN_W, NV_SCREEN_H }, 0.0f, 0, 0, 0, anim_smooth(k)); }
  // The corner was closed: the video stops at once and its place fades out.
  if (cnGone > 0.0f && !mini)
    gfx_color((GfxRect){ cnGoneAt.x, cnGoneAt.y, cnGoneAt.w, cnGoneAt.h }, 18.0f / cnGoneAt.h,
              0, 0, 0, anim_smooth(cnGone));
  if (!mini) {
    lx = -1.0f;
    // On its way to the full screen, closing over the photograph of the page.
    if (is_open && cnPhase != CN_STILL && !cnAtFull) drawMiniFilm(cnAt, now);
    return;
  }
  r = miniDest();
  if (janActive || cnPhase != CN_STILL) { lx = r.x; ly = r.y; lw = r.w; lh = r.h; }
  if (r.x != lx || r.y != ly || r.w != lw || r.h != lh) {
    video_window((int)(r.x + 0.5f), (int)(r.y + 0.5f),
                 (int)(r.w + 0.5f), (int)(r.h + 0.5f));
    lx = r.x; ly = r.y; lw = r.w; lh = r.h;
  }
  // No guia quem desenha e o guia (furo no preview, selo, bordas).
  if (miniGuide) return;
  if (!channelSession) { drawMiniFilm(r, now); return; }
  f = (GfxRect){ r.x, r.y, r.w, r.h };
  colorFocusPlayer(&fr, &fg, &fb);
  // Hole with the SAME radius as the ring: without it the video plane is
  // rectangular and the frame's corners escape outside the rounded frame.
#if defined(NV_MAC_VIDEO)
  mac_video_draw();
#else
  gfx_hole_radius(f, 0.14f);
#endif
  // Thickness in pixels (gfx_ring): NV_RING_FOCUS / f.w gave 2.25 px on a 16:9
  // frame, because the ring measures as a fraction of the HEIGHT.
  gfx_ring(f, 0.14f, NV_RING_FOCUS, fr, fg, fb, 0.85f);
  // The tag is ONE single line inside the hole: red dot + LIVE + channel +
  // program on air, clipped at the frame's right edge so long names don't spill
  // over the ring.
  gfx_color((GfxRect){ f.x, f.y + f.h - 50.0f, f.w, 50.0f },
          0.0f, 0.02f, 0.02f, 0.03f, 0.78f);
  { char rot[160];
    TxtLine lv, nm;
    float lx2 = f.x + 16.0f, ly2;
    EpgProg ag;
    snprintf(rot, sizeof rot, "%s", itemChannel.title_text[0] ? itemChannel.title_text
                                                        : i18n("Channel"));
    if (epgIdx >= 0 && epg_now(epgIdx, time(NULL), &ag)) {
      size_t u = strlen(rot);
      snprintf(rot + u, sizeof rot - u, "  \xc2\xb7  %s", ag.title_text);
    }
    lv = txt_line(TXT_MINI, i18n("LIVE"), 255, 120, 120, 255);
    nm = txt_line(TXT_CAPTION, rot, 246, 247, 252, 255);
    ly2 = f.y + f.h - 50.0f + (50.0f - nm.h) * 0.5f;
    gfx_crop(f.x + 1.0f, f.y + f.h - 50.0f, f.w - 2.0f, 49.0f);
    gfx_color((GfxRect){ lx2, ly2 + (nm.h - 10.0f) * 0.5f, 10.0f, 10.0f },
            0.5f, 0.96f, 0.24f, 0.24f, 1.0f);
    lx2 += 18.0f;
    txt_draw_alpha(lv, lx2, ly2 + (nm.h - lv.h) * 0.5f, 1.0f);
    lx2 += lv.w + 14.0f;
    txt_draw_alpha(nm, lx2, ly2, 0.96f);
    gfx_no_crop(); }
  // The key hint lives in a dark pill under the frame: loose text over Home got
  // lost in the background, and "floated" when the thumbnail covered another
  // screen.
  { TxtLine l = txt_line(TXT_MINI,
        i18n("Blue: full screen · Back: close"), 205, 208, 216, 255);
    gfx_color((GfxRect){ f.x, PLR_PIP_Y + PLR_PIP_H + 10.0f,
                       l.w + 30.0f, l.h + 14.0f },
            0.14f, 0.02f, 0.02f, 0.03f, 0.72f);
    txt_draw_alpha(l, f.x + 15.0f,
                       PLR_PIP_Y + PLR_PIP_H + 10.0f + 7.0f, 0.9f); }
}

// The row's last button: "Episodes" on a series, "Related" on a movie that has
// something to show. On a movie with no related titles it disappears, instead
// of sitting there doing nothing.
static int controlsVisible(int *out) {
  int n = 0;
  const CatItem *ci = cat_item(idx);
  int hasNext = epT > 0 && player_next_episode();
  out[n++] = PLR_PLAY;
  if (!ehChannel()) {
    out[n++] = PLR_BACK10;
    out[n++] = PLR_ADVANCE10;
    out[n++] = PLR_RESTART;
  }
  if (epT > 0) out[n++] = PLR_EPISODES;
  // Up next: the next episode on a series; on a movie, the watch queue (1.6).
  if (hasNext) out[n++] = PLR_UP_NEXT;
  else if (!ehChannel() && epT <= 0) { int o[QUEUE_MAX]; if (queueOthers(o) > 0) out[n++] = PLR_UP_NEXT; }
  if (!ehChannel() && ci && (ci->nCast > 0 || accountGuests() > 0)) out[n++] = PLR_CAST;
  if (!ehChannel()) out[n++] = PLR_PLAYBACK;
  if (hasNext) out[n++] = PLR_NEXT;
  out[n++] = PLR_SOURCES;
  out[n++] = PLR_ASPECT;
  (void)moreActions;
  return n;
}

// THE NEXT-EPISODE CARD WINDOW.
//
// The credits marker comes from outside (intro.c, third-party data) and
// sometimes is simply wrong: the report was "some appeared well before". A
// marker that fires with half an hour of episode ahead isn't credits, and
// obeying it blindly pulls the owner out of the episode they're watching.
//
// PROPORTIONAL SANITY WITH A CEILING, not just a fraction.
//
// The first version of this guard accepted the marker with up to 20% of the
// episode ahead, and 20% of 50 min is TEN MINUTES — the report after it was
// still "still appears before the end", and rightly so: ten minutes before the
// end isn't credits by any measure. The fraction alone fails on long episodes.
//
// Now: at most 10% of the episode, at most 5 minutes, and never less than the 2
// minutes of the rule below (otherwise the guard would be tighter than the
// fallback and the marker would never count).
// 22 min -> 132 s     50 min -> 300 s     80 min -> 300 s
#define PLR_CRED_FRACTION 0.10
#define PLR_CRED_CEILING_S 300.0
#define PLR_CRED_FLOOR_S 120.0

static double credWindowOf(double durSec) {
  double j = durSec * PLR_CRED_FRACTION;
  if (j > PLR_CRED_CEILING_S) j = PLR_CRED_CEILING_S;
  if (j < PLR_CRED_FLOOR_S) j = PLR_CRED_FLOOR_S;
  return j;
}
static double credWindow(void) { return credWindowOf(durationSec); }

// THE RULE ALONE, without the player state and without logging: it's what the
// test can call. offerNext() below is it plus reading the two marker sources
// and the two diagnostic lines.
int player_rule_next(double posSec, double durSec, double cred) {
  if (durSec <= 1.0) return 0;
  if (cred > 1.0 && durSec - cred <= credWindowOf(durSec))
    return posSec >= cred;   // marker accepted: it rules, and only it
  return durSec - posSec <= PLR_CRED_FLOOR_S;
}

// See the long note in player.h. Here only the math: the same rule as the card,
// plus the 60 s slack player_end already applied — it covers whoever exits past
// the end on a title with no marker and too short for the 120 s to mean
// anything.
int player_rule_finished(double posSec, double durSec, double cred) {
  if (durSec <= 1.0) return 0;
  if (posSec >= durSec - 60.0) return 1;
  return player_rule_next(posSec, durSec, cred);
}

static int offerNext(void) {
  const CatEp *p=player_next_episode();
  if(!p||durationSec<=1)return 0;
  // TWO SOURCES, IN THIS ORDER, and it's the same order as posplay.c: the
  // Matroska chapter describes THIS copy, TheIntroDB describes the release.
  // This function only looked at TheIntroDB (via intro_active), so an MKV
  // episode with a credits chapter had the chapter ignored here and obeyed in
  // the movie panel — two different readings of the same file.
  double cred = video_credits();
  if (cred <= 1.0) cred = intro_credits_sec();
  if (cred > 1.0) {
    // SANITY: see the credWindow note above. A marker that leaves more than the
    // window isn't credits, it's wrong data — falls to the rule below.
    double left2 = durationSec - cred, window = credWindow();
    int accepted = left2 <= window;
    // ONE LINE PER MARKER, not per frame. Both sides are logged
    // on purpose: only the refused one appeared in the log, and so "still
    // appears before the end" couldn't be measured — there was no way to know
    // whether what opened the card was the accepted marker or the 2-minute rule
    // with a wrong duration.
    if (!credNotified || credNotifiedEm != cred) {
      credNotified = 1; credNotifiedEm = cred;
      printf("[posplay] credits %s: start at %.0fs of %.0fs (%.0fs left, window %.0fs)\n",
             accepted ? "accepted" : "REFUSED", cred, (double)durationSec,
             left2, window);
      fflush(stdout);
    }
    // THERE'S AN ACCEPTED MARKER: IT RULES, AND ONLY IT.
    //
    // This `return` is the fix for #34. Before, an accepted marker didn't stop
    // the 2-minute rule just below from running first: on every episode whose
    // credits start LESS than 120 s from the end — which is most — the card
    // rose before the marker that existed precisely to hold it. The marker was
    // read, approved, and served no purpose.
    //
    // It's the same guard the movie got in 1.0.35 (posplay.c: "there's a marker
    // and
    // it hasn't arrived yet: DON'T fall to plan B"). The series had been left
    // out.
    // 2 = a real credits marker opened the window: the Up Next card may start
    // its countdown right away (posplay.c).
    if (accepted) return player_rule_next(posSec, durationSec, cred) ? 2 : 0;
  }
  // FALLBACK with nobody's data. If the duration is wrong, IT is what opens the
  // card early — that's why the line below says where it came from.
  if (durationSec - posSec <= PLR_CRED_FLOOR_S) {
    if (!credEndNotified) {
      credEndNotified = 1;
      printf("[posplay] last 2 min: pos %.0fs of %.0fs\n",
             (double)posSec, (double)durationSec);
      fflush(stdout);
    }
    return 1;
  }
  return 0;
}

// "Next episode" in the skip slot: a series with a next episode, inside the
// credits (TheIntroDB credits segment or the next-episode window), with the
// Up Next card not on screen.
static int pillNext(void) {
  double endT; int kind = 0;
  if (ehChannel() || epT <= 0 || posplay_visible() || !player_next_episode()) return 0;
  if (intro_active(posSec, &endT, &kind) && kind == INTRO_CREDITS) return 1;
  return offerNext() != 0;
}
// The last minutes of an episode that has a next one: app.c preloads the
// next episode's sources while this is true.
int player_preload_next(void) {
  if (!is_open || leaving || ehChannel() || epT <= 0 || durationSec <= 60.0f ||
      !player_next_episode()) return 0;
  if (durationSec - posSec <= 240.0f) return 1;
  return offerNext() != 0;
}
static void triggerSkip(double end_pos) {
  if (end_pos < 0.0) {
    const CatEp *px = player_next_episode();
    if (px) { pedNextT = px->season; pedNextE = px->episode2; }
    return;
  }
  posSec = (float)skipDest(end_pos);
  if (withVideo) playerSeek(posSec);
}

// Every key wakes the controls, including one that already performed an action:
// on the device no command happens with the bar hidden without bringing the bar
// along — the user needs to see the effect of what they pressed.
static void wake(void) {
  // Home leaves hundreds of rasterized lines in the text cache. When showing
  // the controls after a while of video, release the ones no longer used before
  // creating the OSD's new lines in the TV's memory.
  if (!visible) txt_prune_inactive(120);
  visible = 1; lastInput = SDL_GetTicks();
  pause_screen_defer();
}

// SEEK AMOUNT ("+0:50", "-1:40"). Taps that follow each other while the last
// one is still on screen add up from the same starting point, the way a
// YouTube/Netflix double-tap counter does; the value shown is frozen at the
// chosen position, so it doesn't tick up with playback afterwards.
static void markDelta(float before, float after) {
  Uint32 t = SDL_GetTicks();
  // Summed step by step (not "now minus where we started") so three taps of
  // 10 s read +0:30 even when playback was mid-second.
  if (!deltaUntil || (Sint32)(t - deltaUntil) >= 0) deltaTarget = 0.0f;
  deltaTarget += roundf(after - before);
  deltaUntil = t + PLR_PREVIEW_MS;
}

static const float VEL_OPTIONS[] = { 0.5f, 0.75f, 1.0f, 1.25f, 1.5f, 2.0f };
#define VEL_N ((int)(sizeof VEL_OPTIONS / sizeof VEL_OPTIONS[0]))
// The watch queue minus the title playing now: what "Up next" offers on a movie.
static int queueOthers(int out[QUEUE_MAX]) {
  const CatItem *ci = cat_item(idx);
  int n = 0;
  for (int i = 0; i < queue_n() && n < QUEUE_MAX; i++) {
    const QueueItem *f = queue_item(i);
    if (f && !(ci && ci->imdb[0] && !strcmp(f->imdb, ci->imdb))) out[n++] = i;
  }
  return n;
}
static int panelSideN(void) {
  const CatItem *ci = cat_item(idx);
  if (panelSide == PNL_QUEUE) { int o[QUEUE_MAX]; return queueOthers(o); }
  if (panelSide == PNL_CAST) return (ci ? ci->nCast : 0) + (nGuests > 0 ? 1 + nGuests : 0);
  if (panelSide == PNL_PLAYBACK) return VEL_N + 2;   // speeds + sleep timer + technical info
  if (panelSide == PNL_ASPECT) { int o[PLR_ASP_N]; return aspectList(o); }
  if (panelSide == PNL_PERSON) return person_n_credits();
  return 0;
}
static void eventPanelSide(SDL_Keycode k) {
  int n;
  updateGuests();
  n = panelSideN();
  // FILMOGRAPHY of a cast member over the video: BACK or LEFT returns to the
  // Cast list, on the face it came from. The credits are information only,
  // so OK does nothing: opening a title would end the episode.
  if (panelSide == PNL_PERSON &&
      (k == SDLK_ESCAPE || k == SDLK_AC_BACK || k == SDLK_BACKSPACE ||
       k == SDLK_DELETE || k == SDLK_LEFT)) {
    panelSide = PNL_CAST; panelFocus = personBack; panelTop = 0;
    return;
  }
  if (k == SDLK_ESCAPE || k == SDLK_AC_BACK || k == SDLK_BACKSPACE ||
      k == SDLK_DELETE || k == SDLK_LEFT) { panelSide = PNL_NONE; return; }
  if (k == SDLK_UP && panelFocus > 0) {
    panelFocus--;
    if (panelSide == PNL_CAST && panelFocus == castHeader())
      panelFocus = panelFocus > 0 ? panelFocus - 1 : panelFocus + 1;
  } else if (k == SDLK_DOWN && panelFocus + 1 < n) {
    panelFocus++;
    if (panelSide == PNL_CAST && panelFocus == castHeader() && panelFocus + 1 < n) panelFocus++;
  }
  else if ((k == SDLK_RETURN || k == SDLK_KP_ENTER) && panelSide == PNL_PLAYBACK) {
    if (panelFocus < VEL_N) video_speed(VEL_OPTIONS[panelFocus]);
    else if (panelFocus == VEL_N) sleep_cycle(SDL_GetTicks());
    else statsVisible = !statsVisible;
  } else if ((k == SDLK_RETURN || k == SDLK_KP_ENTER) && panelSide == PNL_QUEUE) {
    int o[QUEUE_MAX], m = queueOthers(o);
    const QueueItem *f = panelFocus < m ? queue_item(o[panelFocus]) : NULL;
    if (f) { snprintf(pedQueue, sizeof pedQueue, "%s", f->imdb); panelSide = PNL_NONE; }
  } else if ((k == SDLK_RETURN || k == SDLK_KP_ENTER) && panelSide == PNL_CAST) {
    // OK on a face opens their filmography, as on the title page.
    const CatItem *ci = cat_item(idx);
    int g = ci && panelFocus > ci->nCast && castHeader() >= 0 ? panelFocus - ci->nCast - 1 : -1;
    long id = 0; const char *nm = "", *ft = "";
    if (g >= 0 && g < nGuests) { id = guests[g].tmdb; nm = guests[g].name_str; ft = guests[g].photo; }
    else if (ci && panelFocus < ci->nCast) {
      id = ci->cast[panelFocus].tmdb; nm = ci->cast[panelFocus].name_str; ft = ci->cast[panelFocus].photo;
    }
    if (id > 0) {
      person_request(id, nm, ft);
      personBack = panelFocus;
      panelSide = PNL_PERSON; panelFocus = panelTop = 0;
    }
  } else if ((k == SDLK_RETURN || k == SDLK_KP_ENTER) && panelSide == PNL_ASPECT) {
    // Applies at once and keeps the list open, so modes can be compared on
    // the picture; BACK closes it. The check mark is the confirmation, so no
    // toast on top.
    int o[PLR_ASP_N], m = aspectList(o);
    if (panelFocus < m) { player_aspect_set(o[panelFocus]); toastUntil = 0; }
  }
}

// THE CHANNEL'S TWO LINES in the OSD: "NOW hh:mm–hh:mm · title" and "NEXT hh:mm
// · title", from the EPG grid. Without a real grid the channel shows as "LIVE"
// — the truth, instead of an invented program.
static void linesChannel(char *l1, size_t n1, char *l2, size_t n2) {
  time_t nowT = time(NULL);
  EpgProg ag, px;
  struct tm lt;
  if (n1) l1[0] = 0;
  if (n2) l2[0] = 0;
  // item() already returns the session's frozen channel — the index in the
  // catalog may have been remapped by a discovery republish.
  if (!itemChannel.title_text[0]) { if (n1) snprintf(l1, n1, "%s", i18n("LIVE")); return; }
  if (epgIdx == -1 && epg_state() == EPG_READY) {
    epgIdx = epg_match(itemChannel.title_text);
    if (epgIdx < 0) epgIdx = -2;
  }
  if (epgIdx >= 0 && epg_now(epgIdx, nowT, &ag)) {
    char h1[8], h2[8];
    localtime_r(&ag.ini, &lt); strftime(h1, sizeof h1, "%H:%M", &lt);
    localtime_r(&ag.end_pos, &lt); strftime(h2, sizeof h2, "%H:%M", &lt);
    snprintf(l1, n1, "%s  %s\xe2\x80\x93%s  \xc2\xb7  %s",
             i18n("NOW"), h1, h2, ag.title_text);
    if (epg_next(epgIdx, nowT, 0, &px)) {
      char h3[8];
      localtime_r(&px.ini, &lt); strftime(h3, sizeof h3, "%H:%M", &lt);
      snprintf(l2, n2, "%s %s  \xc2\xb7  %s", i18n("Up next"), h3, px.title_text);
    }
  } else {
    snprintf(l1, n1, "%s", i18n("LIVE"));
  }
}

// The CHANNEL bar shows the progress of the PROGRAM on air, not the stream — a
// live one has no end, and posSec against the fallback duration would say "1h12
// of 1h54" over a broadcast that doesn't end.
static float fracChannel(void) {
  time_t nowT = time(NULL);
  EpgProg ag;
  if (epgIdx >= 0 && epg_now(epgIdx, nowT, &ag) && ag.end_pos > ag.ini)
    return anim_clamp((float)(nowT - ag.ini) / (float)(ag.end_pos - ag.ini),
                      0.0f, 1.0f);
  return 0.0f;
}

static void togglePlaying(void) {
  is_playing = !is_playing;
  wantsPlay = is_playing;
  playAskedAt = is_playing && withVideo ? SDL_GetTicks() : 0;
  playAskedPos = posSec;
  if (withVideo) video_pause(!is_playing);
}

// --- WHEN THE VIDEO IS TAKEN AWAY ----------------------------------------------
// The first frames of whatever was loaded: go to the saved place, or back to where this
// session was.
static void resumeStep(double d) {
  if (resumedApplied || !video_ready()) return;
  if (comeBack <= 0.0 && !(resumeSec > 0 || d > 1.0 || resumePct <= 0)) return;
  resumedApplied = 1;
  if (comeBack > 0.0) {
    playerLand(d > 1 ? fmin(comeBack, d) : comeBack);
    comeBack = 0.0;
    if (!wantsPlay && video_playing()) video_pause(1);
  }
  else if (resumeSec > 0) playerLand(resumeFrom(d > 1 ? fmin(resumeSec, d) : resumeSec));
  else if (resumePct > 0) playerLand(resumeFrom(d * resumePct / 100.0));
}
// The same source again, at the same place.
static int reloadHere(int paused) {
  comeBack = seenPos >= 1.0 ? resumeFrom(seenPos) : 0.0;
  resumedApplied = 0; watchPlaying = 0; playAskedAt = 0; endSince = 0;
  if (!video_reload(paused)) return 0;
  printf("[player] same source again at %.0f s%s\n", comeBack, paused ? ", paused" : ""); fflush(stdout);
  if (mini) windowSend(miniDest()); else applyAspect();
  return 1;
}
// Play was pressed after a pause and the picture never moved: the TV let go of the source
// without a word.
static int stuckAfterPlay(void) {
  Uint32 now = SDL_GetTicks();
  if (!playAskedAt) return 0;
  if (!wantsPlay || fabs(video_pos() - playAskedPos) > 0.4 || video_finished()) { playAskedAt = 0; return 0; }
  if (scrubbing || !video_ready() || video_buffering_ms() > 0) { playAskedAt = now; playAskedPos = video_pos(); return 0; }
  return now - playAskedAt >= (video_seeking() ? PLR_STUCK_SEEK_MS : PLR_STUCK_MS);
}
int player_rescue(void) {
  Uint32 now = SDL_GetTicks();
  if (!(is_open || mini) || !withVideo || channelSession || away || leaving || errorSource ||
      waitingSource || seenPos < 1.0 || recap_holds()) return 0;
  if (video_finished() || !(video_failed() || video_lost() || stuckAfterPlay())) return 0;
  playAskedAt = 0;
  if (rescuedAt && now - rescuedAt < PLR_RESCUE_MS) return -1;
  rescuedAt = now;
  return reloadHere(!wantsPlay) ? 1 : -1;
}
int player_is_away(void) { return away; }
// ANOTHER APP TOOK THE SCREEN. The system may take the decoder and may close this app too,
// so everything Back would have saved is saved now, and the film waits paused.
void player_away(void) {
  if (away || channelSession || !(is_open || mini) || leaving) return;
  if (scrubbing) finishJump();
  watchCheckpoint(1);
  away = 1; awaySince = SDL_GetTicks();
  // The focus goes first (player_glance) and may have said it a moment ago.
  if (seenPos >= 1.0 && !recap_holds() && fabs(seenPos - toldPos) > 1.0) tellPlace(seenPos, seenDur);
  printf("[player] another app in front at %.0f s: saved\n", seenPos); fflush(stdout);
}
// The focus alone went (a system panel over the film): it plays on, but the place is kept.
void player_glance(void) {
  if (away || channelSession || !(is_open || mini) || leaving) return;
  watchCheckpoint(1);
  if (seenPos >= 1.0 && !recap_holds() && !toldFinished && fabs(seenPos - toldPos) > 30.0) tellPlace(seenPos, seenDur);
}
void player_back(void) {
  Uint32 now = SDL_GetTicks(), gone = now - awaySince;
  if (!away) return;
  away = 0;
  if (!(is_open || mini) || !withVideo || errorSource || waitingSource) return;
  lastInput = now;
  if (is_open && !recap_holds()) wake();
  if (video_finished()) return;
  if (video_failed() || video_lost() || gone >= PLR_AWAY_MS) {
    rescuedAt = 0;   // coming back is not the source's fault
    if (reloadHere(!wantsPlay)) return;
  }
  if (wantsPlay && video_ready() && !recap_holds()) {
    video_pause(0);
    playAskedAt = now; playAskedPos = video_pos();
  }
}
// While it is away nothing here moves; a source that only opens now waits too.
static void awayStep(void) {
  if (withVideo && video_ready() && video_playing()) video_pause(1);
}

static void enableButton(int id) {
  const CatEp *next;
  buttonTransport = id;
  switch (id) {
    case PLR_PLAY: togglePlaying(); break;
    case PLR_BACK10:
    case PLR_ADVANCE10:
      { float before = posSec;
      posSec += id == PLR_BACK10 ? -10.0f : 10.0f;
      if (posSec < 0.0f) posSec = 0.0f;
      if (durationSec > 0.0f && posSec > durationSec - 1.0f) posSec = durationSec - 1.0f;
      markDelta(before, posSec);
      if (withVideo) { playerSeek(posSec); if (!ehChannel()) tracks_catch_up(before, posSec); }
      }
      break;
    case PLR_UP_NEXT:
      next = epT > 0 ? player_next_episode() : NULL;
      if (next) {
        // The panel marks what is playing, with the focus on the next one: OK starts it.
        episodes_open(idx, epT, epE);
        episodes_focus(next->season, next->episode2);
      }
      else { panelSide = PNL_QUEUE; panelFocus = panelTop = 0; }
      break;
    case PLR_CAST:
      updateGuests();
      panelSide = PNL_CAST; panelTop = 0;
      panelFocus = castHeader() == 0 ? 1 : 0;   // no main cast: first guest
      break;
    case PLR_PLAYBACK: panelSide = PNL_PLAYBACK; panelFocus = panelTop = 0; break;
    case PLR_RESTART:
      posSec = 0.0f;
      if (withVideo) playerSeek(0.0);
      break;
    case PLR_NEXT:
      next = player_next_episode();
      if (next) { pedNextT = next->season; pedNextE = next->episode2; }
      break;
    case PLR_EPISODES: episodes_open(idx, epT, epE); break;
    case PLR_CC: pedTracks = 2; break;
    case PLR_AUDIO: pedTracks = 1; break;
    case PLR_SOURCES: pedSources = 1; break;
    case PLR_ASPECT: {
      int o[PLR_ASP_N], m = aspectList(o), j;
      panelSide = PNL_ASPECT; panelFocus = panelTop = 0;
      for (j = 0; j < m; j++) if (o[j] == aspect) panelFocus = j;
      break; }
    case PLR_INFO: statsVisible = !statsVisible; break;
    case PLR_MORE:
      moreActions = !moreActions;
      button = moreActions ? PLR_ASPECT : PLR_MORE;
      break;
    default: break;
  }
  wake();
}

// SCRUB. Only applies with the controls up: blindly, an arrow would be an
// invisible jump — with the buttons, whoever presses is looking at the bar.
//
// THREE THINGS THAT WERE WRONG HERE, all reported after use:
//
// 1. Fixed 10 s step. Holding the key, reaching the end of a movie took
// hundreds of repeats. Now the step grows with insistence.
//
// 2. The bar WENT BACK by itself to where it was. The cause wasn't the jump:
//   it's that
// player_update rewrites posSec with video_pos() every frame, and the
// pipeline command is delayed 350 ms on purpose (SEEK_REST_MS, so as
// not to send four positions when the owner wanted one). In the gap between one
// thing
// and the other, the real position was still the old one and erased the one the
// owner just
// chose. While scrubbing, the scrub owns posSec.
//
// 3. Scrubbing WHILE PLAYING made the loading icon and the panel flicker: each
//   jump
// touched the pipeline with the video running. Now the video PAUSES when the
// scrub starts and plays again by itself when it ends, if it was playing — and
// the
// pipeline gets ONE position, at the end, instead of one per press.
static float scrubFrom;   // where the film was when the scrub began
static void jump(int dir) {
  float step = PLR_JUMP_SEC;
  if (!scrubbing) {
    scrubFrom = posSec;
    scrubbing = 1;
    scrubSteps = 0;
    scrubWasPlaying = is_playing;
    if (is_playing && withVideo) { video_pause(1); is_playing = 0; }
  }
  scrubSteps++;
  float before = posSec;
  if      (scrubSteps > PLR_JUMP_D3) step = PLR_JUMP_SEC * 12.0f;
  else if (scrubSteps > PLR_JUMP_D2) step = PLR_JUMP_SEC * 6.0f;
  else if (scrubSteps > PLR_JUMP_D1) step = PLR_JUMP_SEC * 3.0f;
  posSec += dir * step;
  posSec = anim_clamp(posSec, 0.0f, durationSec);
  markDelta(before, posSec);
  scrubLast = SDL_GetTicks();
  previewSec = posSec;
  previewUntil = scrubLast + PLR_PREVIEW_MS;
}

// End of scrub: sends the chosen position and restores the previous state.
static void finishJump(void) {
  if (!scrubbing) return;
  scrubbing = 0;
  previewSec = posSec;
  previewUntil = SDL_GetTicks() + PLR_PREVIEW_MS;
  if (withVideo) {
    playerSeek(posSec);
    if (!ehChannel()) tracks_catch_up(scrubFrom, posSec);
    if (scrubWasPlaying) { video_pause(0); is_playing = 1; }
  }
}

// --- THE NEW CONTROLS (deck.c) ------------------------------------------------
// What is playing and what the keys do to it stays here; deck.c draws and keeps the
// rows. Live channels stay with the row of buttons.
#define PLR_DECK_REST_MS  900u    // the seek lands this long after the last press
#define PLR_DECK_STAYS_MS 700u    // and its view stays a moment on the place it chose
static float  deckHush;           // the subtitles step aside for the seek and the pause screen
static int deckOn(void) { return settings_player_light() && !ehChannel(); }
int player_light(void) { return deckOn(); }
static int deckSeeking(void) { return deckOn() && visible && (scrubbing || (deckStays && (Sint32)(deckStays - SDL_GetTicks()) > 0)); }
static DeckNow deckNow(void) {
  DeckNow n;
  double end_pos = 0; int kind = 0;
  memset(&n, 0, sizeof n);
  n.c = item(); n.idx = idxCurrent(); n.season = epT; n.episode2 = epE; n.line = lineEpShown();
  n.pos = posSec; n.dur = durationSec; n.from = scrubFrom;
  n.playing = is_playing || (scrubbing && scrubWasPlaying);   // a seek holds the film by itself
  n.seeking = deckSeeking();
  n.up = visible && !sheetIsOpen && recap_shown() <= 0.0f;   // not over the card that still fades
  if (!posplay_visible() && !pause_screen_visible()) {
    if (pillNext()) {
      double cred = video_credits() > 1.0 ? video_credits() : intro_credits_sec();
      n.skip = i18n("Next episode");
      n.skipFill = cred > 1.0 && posSec > cred ? (float)((posSec - cred) / fmax(1.0, durationSec - cred)) : 0.0f;
    } else if (intro_active(posSec, &end_pos, &kind)) {
      IntroSpan v[8];
      int m = intro_spans(v, 8);
      n.skip = i18n(kind == INTRO_SUMMARY ? "Skip recap" : kind == INTRO_CREDITS ? "Skip credits" : "Skip intro");
      for (int i = 0; i < m; i++)
        if (v[i].kind == kind && posSec >= v[i].start && v[i].end_pos > v[i].start && posSec < v[i].end_pos)
          n.skipFill = (float)((posSec - v[i].start) / (v[i].end_pos - v[i].start));
    }
  }
  if (statsVisible) {
    char res[16], audio[64]; const char *b[4]; int ia;
    buildBadges(b, res, audio, &ia);
    snprintf(n.info[0], sizeof n.info[0], "%d \xc3\x97 %d   %s", video_width(), video_height(),
             video_has_dolby_vision() ? "Dolby Vision" : video_hdr());
    snprintf(n.info[1], sizeof n.info[1], "%s", audio);
    // The film's own TrueHD can't be played here: said, so that the 7.1 of the file's name
    // doesn't look lost.
    if (video_left_truehd() && audio[0]) {
      size_t k = strlen(n.info[1]);
      snprintf(n.info[1] + k, sizeof n.info[1] - k, "   %s", i18n("(this TV can't play its TrueHD)"));
    }
    stream_about_current(n.info[2], sizeof n.info[2]);
    snprintf(n.info[3], sizeof n.info[3], i18n("%.0f s buffered"), fmax(0.0, video_buffer_end() - posSec));
  }
  return n;
}
static void deckDo(DeckAsk a) {
  switch (a.what) {
    case DECK_NOTHING: return;
    case DECK_CLOSE:      deck_row_close(); break;
    case DECK_EPISODE:    deck_row_close(); pedNextT = a.season; pedNextE = a.episode2; break;
    case DECK_QUEUE:      deck_row_close(); snprintf(pedQueue, sizeof pedQueue, "%s", a.imdb); break;
    case DECK_SOURCE:     deck_row_close(); pedSource = a.source + 1; break;
    case DECK_SOURCES:    deck_row_close(); pedSources = 1; break;
    case DECK_TRACKS:     deck_row_close(); pedTracks = 2; break;
    case DECK_START_OVER: deck_row_close(); posSec = 0.0f; if (withVideo) playerSeek(0.0); break;
    case DECK_INFO:       statsVisible = !statsVisible; break;
    case DECK_SHAPE: {
      int o[PLR_ASP_N], m = aspectList(o), at = 0;
      for (int j = 0; j < m; j++) if (o[j] == aspect) at = j;
      player_aspect_set(o[(at + 1) % m]); toastUntil = 0;
      break; }
    case DECK_PLAY:       togglePlaying(); break;
    case DECK_SKIP:       { double end_pos; if (spanSkippable(&end_pos)) triggerSkip(end_pos); } break;
    case DECK_SEEK:       posSec = (float)a.sec; if (withVideo) playerSeek(posSec); break;
  }
  soBar = 0;
  wake();
}
// Every key with the controls up. OK pauses, Left and Right seek, Down opens the row,
// Up presses the skip pill.
static void deckEvent(SDL_Keycode k) {
  int ok = k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE;
  int dir = k == SDLK_LEFT ? -1 : k == SDLK_RIGHT ? 1 : 0;
  if (deck_row_is_open()) { DeckNow n = deckNow(); deckDo(deck_key(k, &n)); return; }
  if (dir) {
    wake();
    // Turning back starts again with small steps.
    if (scrubbing && (posSec - scrubFrom) * dir < 0) scrubSteps = 0;
    jump(dir);
    return;
  }
  if (scrubbing || deckSeeking()) {
    int was = scrubbing;
    finishJump();
    deckStays = 0;
    if (ok) { if (!was) togglePlaying(); if (soBar && is_playing) visible = 0; else wake(); return; }
    soBar = 0; wake();
    return;
  }
  if (ok) togglePlaying();
  else if (k == SDLK_UP) { double end_pos; if (spanSkippable(&end_pos)) triggerSkip(end_pos); }
  else if (k == SDLK_DOWN && !(coverOn() && coverSeen() > .5f)) {   // not under the picture of a film that is opening
    DeckNow n = deckNow(); deck_row_open(&n);
  }
  wake();
}

void player_event(const SDL_Event *e) {
  // The post-playback panel eats the key when it's on air; it's the most recent
  // thing on screen and the owner is looking at it. 2 is DOWN: it dismisses the
  // panel AND asks for the time bar back, which is the gesture the owner
  // described ("if you click down it rises and shows the player").
  { int r = posplay_event(e);
    if (r) { if (r == 2) wake(); return; } }
  if (!is_open || leaving || e->type != SDL_KEYDOWN) return;
  SDL_Keycode k = e->key.keysym.sym;

  // "Where were we?" is over everything. Back leaves: the episode never began.
  switch (errorSource ? RECAP_NOT_MINE : recap_event(k)) {
    case RECAP_EATEN: return;
    case RECAP_LEAVE: leaving = 1; askedQuit = 1; return;
    default: break;
  }
  if (panelSide) { eventPanelSide(k); wake(); return; }
  if (deckOn() && visible && !errorSource && !player_loading() &&
      (k == SDLK_ESCAPE || k == SDLK_AC_BACK || k == SDLK_BACKSPACE || k == SDLK_DELETE)) {
    if (deck_row_is_open()) { deckEvent(k); return; }
    // Back in the middle of a seek: to where it began. The video never moved.
    if (scrubbing) {
      scrubbing = 0; deckStays = 0; previewUntil = 0; deltaUntil = 0;
      posSec = scrubFrom;
      if (withVideo && scrubWasPlaying) { video_pause(0); is_playing = 1; }
      if (soBar) visible = 0; else wake();
      return;
    }
  }
  // 1.6: BACK with the controls up only hides them (DOWN now opens Audio and
  // subtitles, so it can no longer be the hide key). A second BACK leaves.
  if ((k == SDLK_ESCAPE || k == SDLK_AC_BACK || k == SDLK_BACKSPACE ||
       k == SDLK_DELETE) && visible && !soBar && !pause_screen_visible() &&
      !errorSource && !player_loading()) {   // still opening: nothing to hide, it leaves
    player_hide_controls();
    return;
  }
  if (k == SDLK_ESCAPE || k == SDLK_AC_BACK || k == SDLK_BACKSPACE ||
      k == SDLK_DELETE) {
    leaving = 1; askedQuit = 1;
    return;
  }
  // THE ERROR SCREEN: Left/Right between its two buttons, OK presses the lit
  // one. Nothing else on screen answers, so the other keys stop here (Back was
  // handled above). Channels keep their own watchdog.
  if (errorSource && !ehChannel()) {
    if (k == SDLK_LEFT) errorButton = 0;
    else if (k == SDLK_RIGHT) errorButton = 1;
    else if (k == SDLK_RETURN || k == SDLK_KP_ENTER) errorPress(errorButton);
    return;
  }

  // PAUSE PANEL: while it's up, the key is ITS. Comes before everything else
  // (including the aspect key) because that's what the web does — there the `if
  // (this.pauseOverlayVisible)` branch swallows the whole event
  // (playerScreen.js:22191). A panel that covers the screen's info and doesn't
  // respond to the first press reads as a freeze.
  // PHYSICAL PLAY/PAUSE KEY (#109): toggles and puts focus on Play, in any
  // controls state. Before, the Samsung translated Play/Pause into Enter
  // (tools/tizen-shell.html) — with the controls up and focus on Subtitles,
  // Audio or Aspect, "Pause" opened that button's sheet instead of pausing. Now
  // the shell sends the keyboard Pause key (keyCode 19 -> SDLK_PAUSE) and C
  // treats it as what it is. SDLK_AUDIOPLAY/STOP cover SDL builds that map
  // media keys (Mac; LG, if the firmware delivers them — not verified).
  if (k == SDLK_PAUSE || k == SDLK_AUDIOPLAY) {
    togglePlaying(); button = buttonTransport = PLR_PLAY; barFocus = 0; skipFocus = 0;
    wake(); return;
  }
  // Playing again from the pause screen, the film is alone at once.
  if (deckOn() && pause_screen_visible() &&
      (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) && pause_screen_event(e) == PAUSE_SCREEN_RESUME) {
    if (!is_playing) togglePlaying();
    visible = 0; soBar = 0; pause_screen_defer();
    return;
  }
  if (pause_screen_visible()) {
    int r = pause_screen_event(e);
    if (r == PAUSE_SCREEN_RESUME) { togglePlaying(); wake(); return; }
    if (r == PAUSE_SCREEN_CONSUMED) { wake(); return; }
  }

  // CONTROLS HIDDEN: any direction only wakes the interface. A direct OK
  // pauses/resumes without navigating anything — it's the device's gesture: one
  // press in the center and the video obeys, with no steps in between.
  // THE ASPECT KEY always works, with controls up or hidden. On the web the
  // mode only changes via a button inside "More Actions" — two steps with a
  // cursor that doesn't exist here. On a TV the gesture has to be one press,
  // and the notice that rises on the change already says which mode was
  // entered, so the key doesn't even need the interface open. 0 is the free key
  // on the LG remote.
  if (k == SDLK_0 || k == SDLK_KP_0) { player_aspect_cycle(); return; }

  // LIVE CHANNEL: the guide is its remote control. DOWN and the BLUE button
  // open the guide overlay in any state — controls up or hidden — and that's
  // where "what's on / change channel" lives. CH+/- (scancodes 480/481 from
  // LG's SDL_webOS.h) zap in guide order with no overlay in between; on Tizen
  // CH+ already arrives here as "s" through the shell (tizen-shell.html).
  if (ehChannel()) {
    int sc = e->key.keysym.scancode;
    if (sc == NV_SCANCODE_CH_UP)   { pedZap = 1;  return; }
    if (sc == NV_SCANCODE_CH_DOWN) { pedZap = -1; return; }
    if (k == SDLK_DOWN || k == SDLK_s || sc == NV_SCANCODE_BLUE) {
      pedGuide = 1; return;
    }
  }

  // QUICK INFO (Roro's pick, 2026-12-07): UP with the controls hidden, the
  // remote's GREEN key or `i` pauses and raises the pause screen at once:
  // title, episode, ratings, synopsis and cast, without leaving the player. OK
  // resumes; any other key gives the controls back. UP over a skip-intro
  // segment keeps going to the Skip button.
  { int sc = e->key.keysym.scancode;
    if (!ehChannel() && !errorSource && !player_loading() && !offerNext() && !posplay_visible() &&
        ((k == SDLK_UP && !visible && !spanSkippable(NULL)) ||
         sc == NV_SCANCODE_GREEN || k == SDLK_i)) {
      if (is_playing) togglePlaying();
      visible = 0; soBar = 0;
      pause_screen_already();
      return;
    } }

  if (!visible) {
    // Everything that wakes from here wakes WHOLE; only the seek below asks for
    // just the bar again. Without this a soBar from an old, already erased seek
    // stayed in effect for the next DOWN.
    soBar = 0;
    if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) {
      // The next episode is NO longer handled here: posplay_event runs before
      // everything in player_event and already consumes OK while the card is on
      // air. Keeping this line would make OK trigger the switch twice.
      { double end_pos;if(spanSkippable(&end_pos)){ triggerSkip(end_pos); return; } }
      // OK with the controls hidden is Play/Pause: the controls rise with focus
      // ON PLAY, not where it was last time (Subtitles, Audio, Aspect). Without
      // this the next OK opened that sheet (#109).
      button = buttonTransport = PLR_PLAY; barFocus = 0;
      togglePlaying(); wake(); return;
    }
    // LEFT/RIGHT HIDDEN ARE SEEK (#121), the YouTube and
    // Netflix gesture: the controls rise with focus ON THE BAR and the first
    // press already moves. Before they only woke, with focus on the buttons,
    // and the next press changed button — "I press to forward and focus goes to
    // the buttons". The row is still one DOWN away (or one OK, #109). A live
    // channel has
    // nowhere to seek: there it still only wakes.
    if ((k == SDLK_LEFT || k == SDLK_RIGHT) && !ehChannel()) {
      wake();
      barFocus = 1; skipFocus = 0; soBar = 1;
      if (anim < 0.05f) full = 0.0f;   // from fully off: the rest doesn't even start to rise
      jump(k == SDLK_RIGHT ? 1 : -1);
      return;
    }
    if (deckOn()) { if (k == SDLK_UP || k == SDLK_DOWN) wake(); return; }
    if (k == SDLK_UP || k == SDLK_DOWN || k == SDLK_LEFT || k == SDLK_RIGHT) {
      wake();
      if (spanSkippable(NULL)) { skipFocus = 1; barFocus = 1; }
      else if (k == SDLK_DOWN) barFocus = 0;   // BAIXO revela a fileira
    }
    return;
  }

  if (deckOn()) { deckEvent(k); return; }

  // In the bar-only seek (#128), LEFT/RIGHT keep seeking without bringing the
  // rest; any other key brings the whole controls and keeps working the usual
  // way (DOWN goes to the row, OK confirms/pauses).
  if (soBar && !(barFocus && (k == SDLK_LEFT || k == SDLK_RIGHT))) soBar = 0;

  // OK in the middle of a scrub CONFIRMS the scrub, instead of toggling
  // play/pause. Whoever presses the center with the bar running wants to stop
  // there, and toggling the state would leave the movie paused at the new point
  // — half a command executed.
  if (scrubbing && (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE)) {
    finishJump();
    previewUntil = 0;
    wake();
    return;
  }

  if(k==SDLK_UP || k==SDLK_DOWN || k==SDLK_RETURN || k==SDLK_KP_ENTER || k==SDLK_SPACE) {
    finishJump(); previewUntil=0;
  }

  // CONTROLS UP: focus moves through the buttons and OK presses the focused
  // button.
  if (skipFocus) {
    double end_pos;
    if (!spanSkippable(&end_pos)) skipFocus = 0;          // o trecho acabou por baixo do foco
    else if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) {
      triggerSkip(end_pos);
      skipFocus = 0; wake(); return;
    } else if (k == SDLK_DOWN) { skipFocus = 0; wake(); return; }
    else if (k == SDLK_UP) { wake(); return; }
    else { wake(); return; }                         // left/right: nothing beside
  }
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) {
    // On the bar OK pauses/resumes: it's what's left that's useful, since the
    // bar has no action of its own on the web.
    if (barFocus) { togglePlaying(); wake(); return; }
    enableButton(button);
    return;
  }
  // UP goes to the BAR, which on the web is a real focus target
  // (`.player-progress-shell.focused` thickens the track from 6 to 10px).
  // Without it there was no way to advance the movie via the bar — only the
  // buttons' 10s jumps, which is the defect the owner reported.
  //
  // In Enhanced, UP from the bar goes to the right corner's shortcuts. The
  // sheet only opens with OK on Subtitles or Audio, never by a second UP on the
  // bar.
  // 1.6: the bar sits ABOVE the one row. UP from the row reaches the bar (and
  // from there the skip button, when there is one).
  if (k == SDLK_UP) {
    if (!barFocus) { buttonTransport = button; barFocus = 1; }
    else if (spanSkippable(NULL)) skipFocus = 1;
    wake();
    return;
  }
  if (barFocus) {
    // On the bar, LEFT and RIGHT seek in the movie instead of changing button.
    if (k == SDLK_LEFT)       jump(-1);
    else if (k == SDLK_RIGHT) jump(1);
    else if (k == SDLK_DOWN) {
      barFocus = 0;
      button = buttonTransport;
    }
    wake();
    return;
  }
  // DOWN on the row opens "Audio and subtitles" (the hint under the row says
  // so), straight on the subtitles column, which is the one changed mid-film.
  if (k == SDLK_DOWN) {
    pedTracks = 2;
    wake();
    return;
  }
  // Optional actions (next episode and More panel) leave no gaps in the D-pad.
  if (k == SDLK_LEFT || k == SDLK_RIGHT) {
    int vis[PLR_NBTNS], n = controlsVisible(vis), pos = 0;
    for (int i = 0; i < n; i++) if (vis[i] == button) { pos = i; break; }
    if (k == SDLK_LEFT && pos > 0) button = vis[pos - 1];
    if (k == SDLK_RIGHT && pos + 1 < n) button = vis[pos + 1];
  }
  wake();
}

static void drawCover(const CatItem *c, float a, Uint32 now);
static void drawLoadingShot(Uint32 now);
static int coverOn(void) { return settings_one_row() && !channelSession && !ehChannel(); }

// The cover leaves when the video is really moving: "ready" comes a little before
// the first frame, and a resume still has to jump to its place. A source that
// never moves (paused right away) does not hold it for more than two seconds.
static void coverStep(float dt, Uint32 now) {
  if (!coverOn()) { coverA = 0.0f; if (!player_loading() && !lengthOff()) waitNote[0] = 0; return; }
  // One that is far too short leaves in a moment: nobody has to see it.
  if (player_loading() || (errorSource && !startImage) || lengthOff()) {
    float to = waitingSource ? 0.45f : 0.86f;
    coverA = 1.0f; coverSince = 0; coverShot = 0;
    coverLine = anim_spring(coverLine, to, dt, waitingSource ? 0.55f : 1.1f);
    return;
  }
  if (coverA <= 0.0f) { coverLine = 0.0f; recap_seen(); return; }
  if (!coverSince) { coverSince = now ? now : 1; coverPos = video_pos(); }
  coverLine = anim_spring(coverLine, 1.0f, dt, 14.0f);
  if (video_seeking()) coverPos = video_pos();   // on its way to where it was left: not moving yet
  if (now - coverSince < 200u || app_snap_active()) return;
  if (now - coverSince < 2000u && fabs(video_pos() - coverPos) < 0.08) return;
  coverA = anim_policy_reduced ? 0.0f : coverA - dt / 0.45f;
  if (coverA <= 0.0f) { coverA = 0.0f; coverLine = 0.0f; waitNote[0] = 0; recap_seen(); }
}
// What is left of it on the screen: slow at both ends.
static float coverSeen(void) { return anim_smooth(coverA); }


// THE COVER OVER A VIDEO THAT ALREADY RUNS. The picture's shade is transparency:
// over the video, the film showed through the dark parts on the very first frame.
// So it is painted once, over black, and that photograph is what fades.
static void drawCoverOver(const CatItem *c, Uint32 now) {
  GfxRect screen = { 0, 0, NV_SCREEN_W, NV_SCREEN_H };
  float a = coverSeen();
  if (a <= 0.003f) return;
  // Until it goes it is painted as before, over black: the eyes still open.
  if (coverA >= 1.0f && !coverShot) {
    gfx_color(screen, 0.0f, NV_COLOR_BG_R, NV_COLOR_BG_G, NV_COLOR_BG_B, 1.0f);
    gfx_ambient(1.0f);
    drawCover(c, 1.0f, now);
    return;
  }
  if (!coverShot && gfx_snap_ok() && !app_snap_active()) {
    gfx_snap_begin();
    gfx_color(screen, 0.0f, NV_COLOR_BG_R, NV_COLOR_BG_G, NV_COLOR_BG_B, 1.0f);
    gfx_ambient(1.0f);
    drawCover(c, 1.0f, now);
    gfx_snap_finish();
    coverShot = 1;
  }
  if (coverShot) { gfx_snap_draw_alpha(a); return; }
  gfx_color(screen, 0.0f, NV_COLOR_BG_R, NV_COLOR_BG_G, NV_COLOR_BG_B, a);
  drawCover(c, a, now);
}

// "WHERE WERE WE?" (recap.c), before the episode. The source stands still until it goes.
static void recapStep(float dt, Uint32 now) {
  double dur = withVideo && video_ready() ? video_duration() : 0.0;
  RecapNow n = { idxCurrent(), epT, epE, 0, dur, !waitingSource && withVideo && video_ready(), leaving || errorSource };
  if (dur < 1.0 && watchSession.durSec > 1.0) n.dur = watchSession.durSec;
  if (noResumed) n.resume = -1;
  else n.resume = resumeSec > 0 ? resumeSec : (n.dur > 1.0 ? n.dur : durationSec) * resumePct / 100.0;
  if (errorSource) recap_close();
  recap_update(dt, now, &n);
  if (recapHeld && !recap_holds()) {
    recapHeld = 0;
    video_hold(0);
    is_playing = 1;
    lastInput = now;
  } else if (recapHeld && n.ready && video_playing()) video_pause(1);   // a pipeline that began by itself
}

void player_update(float dt, Uint32 now) {
  if (away) { awayStep(); return; }
  // Nobody is changing the episode any more (Back in the middle of it): light again.
  if (!darkAsked && darkK > 0.0f) darkK = is_open ? anim_clamp(darkK - dt / 0.18f, 0.0f, 1.0f) : 0.0f;
  darkAsked = 0;
  subtitlesPending();
  originalStep();
  if (errorSource)
    for (int i = 0; i < 2; i++)
      errorBtnA[i] = settings_animations_reduced() ? (float)(errorButton == i)
                   : anim_spring(errorBtnA[i], errorButton == i ? 1.0f : 0.0f, dt, NV_SPRING_FOCUS);
  if (panelSide || deck_row_is_open() || stream_sheet_is_open()) lastInput = now;   // what was opened keeps the controls up
  if (deck_row_is_open() && (!deckOn() || !visible || errorSource)) deck_row_close();
  if (is_open && deckOn()) deckDo(deck_clicked());
  // 1.6: the Audio and subtitles sheet pauses the film while it is open and
  // resumes it on close, if it was playing. The controls step aside under it
  // and come back where they were.
  { int is_open_f = tracks_is_open();
    if (is_open_f && !sheetIsOpen) {
      sheetPaused = is_playing && !scrubbing;
      if (sheetPaused) togglePlaying();
    } else if (!is_open_f && sheetIsOpen) {
      if (sheetPaused && !is_playing && is_open && !leaving) togglePlaying();
      sheetPaused = 0;
      wake();
    }
    sheetIsOpen = is_open_f;
    if (is_open_f) lastInput = now; }
  windowStep(now);
  cornerMove(now, dt);
  // SLEEP TIMER (sleep.c): consumed even with the player closed, so an old
  // timer never pauses the next thing someone starts.
  if (sleep_won(now) && is_open && withVideo) {
    if (is_playing) togglePlaying();
    player_toast(i18n("Sleep timer: video paused"), 6000);
  }
  if (mini && !channelSession) miniFilmStep(now);
  if (!is_open) {
    return;
  }

  recapStep(dt, now);
  // The opening screen without the cover fades out over the first frames.
  { int is = !coverOn() && player_loading() && !errorSource;
    if (wasLoading && !is && !leaving && !errorSource && withVideo) { app_snap_of(drawLoadingShot); recap_seen(); }
    wasLoading = is; }
  const float entryWas = entry;
  entry = anim_spring(entry, leaving ? 0.0f : 1.0f, dt, NV_SPRING_SCREEN);
  coverStep(dt, now);
  // Marks the first frame WITH AN IMAGE. It's from here the parental guide
  // counts its time — counting from the screen opening would make the guide
  // spend its window while the app was still looking for a source, and it would
  // disappear before the movie appeared.
  if (!startImage && withVideo && video_ready() && !recap_holds()) { startImage = now; wake(); }
  // Back to the page. While the source was still opening there is only a picture
  // here: the page fades in from it. A film cannot be photographed on the TV: it
  // goes down to black and the page comes up from there.
  if (leaving && entry > 0.02f) {
    int film = player_with_video() && !player_loading() && coverSeen() < 0.5f;
    if (film && !anim_policy_reduced && leaveK < 1.0f) {
      leaveK = anim_clamp(leaveK + (dt > 0.033f ? 0.033f : dt) / 0.18f, 0.0f, 1.0f);
      entry = entryWas;
    } else {
      entry = entryWas;
      if (film || !app_snap_of(player_draw)) app_snap_black();
      entry = 0.0f;
    }
  } else leaveK = 0.0f;
  if (leaving && entry < 0.02f) {
    is_open = 0; leaving = 0; entry = 0.0f; notifyShellIsOpen(0);
    tracks_close(); episodes_close();   // drawn on their own, player_end comes a frame later
    return;
  }

  // With a pipeline, position and duration come FROM IT; dt only serves the
  // animations. The summed clock still exists for when there's no video (on the
  // Mac, or if the source fails): without it the bar would stay at zero and the
  // screen would lie saying nothing is happening.
  // The rectangle depends on the FRAME's aspect, and it only exists when
  // videoInfo arrives — seconds after opening. Without this re-read the mode
  // would stay computed with the 16:9 guess forever, and on a 3840x1606 file
  // (the real case measured on this TV) "Original" would crop the image.
  if (withVideo) {
    static int ultLarg, ultAlt;
    int lw = video_width(), lh = video_height();
    if (lw != ultLarg || lh != ultAlt) { ultLarg = lw; ultAlt = lh; applyAspect(); }
  }

  // VIDEO SHRINK: target set by the credits panel, and the path to it in a few
  // spaced steps. `shrinksEm` is the next allowed moment — without it this
  // would become one pipeline call per frame.
  // Series no longer shrink (Roro, 2026-12-07): the Up Next card sits over the
  // full-screen credits, like Max and Disney+. The movie's related row still
  // needs the room, except in film light, where the posters stand on the film.
  { const CatItem *ciE = item();
    int seriesE = ciE && !strcmp(ciE->kind, "series");
    shrinksTarget = (posplay_visible() && withVideo && !seriesE && !deckOn()) ? 1.0f : 0.0f; }
  if (shrinksT != shrinksTarget && now >= shrinksEm) {
    float step = 1.0f / (float)PLR_ENC_STEPS;
    if (shrinksT < shrinksTarget) {
      shrinksT += step;
      if (shrinksT > shrinksTarget) shrinksT = shrinksTarget;
    } else {
      shrinksT -= step;
      if (shrinksT < shrinksTarget) shrinksT = shrinksTarget;
    }
    shrinks = 1.0f - (1.0f - PLR_ENC_TARGET) * smoothEnc(shrinksT);
    shrinksEm = now + PLR_ENC_MS;
    applyAspect();
  }

  // End of scrub by inactivity: the remote doesn't send a reliable KEYUP, so
  // silence decides the person let go.
  if (scrubbing && now - scrubLast > (deckOn() ? PLR_DECK_REST_MS : PLR_SCRUB_END_MS)) {
    finishJump();
    if (deckOn()) { deckStays = now + PLR_DECK_STAYS_MS; if (!deckStays) deckStays = 1; }
  }
  // The seek began with only the film on screen: that is what it goes back to.
  if (deckStays && (Sint32)(now - deckStays) >= 0) {
    deckStays = 0;
    if (soBar && deckOn() && !scrubbing) { if (is_playing) visible = 0; else { soBar = 0; wake(); } }
  }
  // The bar swells while seeking and for a moment after, then settles back.
  seekGrows = anim_spring(seekGrows,
                         (scrubbing || (deltaUntil && (Sint32)(deltaUntil - now) > 0)) ? 1.0f : 0.0f,
                         dt, NV_SPRING_FOCUS);

  if (withVideo && video_active()) {
    double d = video_duration();
    // SCRUBBING, the position is the one the owner chose. Reading video_pos()
    // here was what made the bar jump back on each key repeat.
    if (!scrubbing) posSec = (float)video_pos();
    int off = lengthOff();
    if (d > 1.0) {
      durationSec = (float)d;
      if (!off) seekr_duration(d);
      if (!scrubbing && !off) seekr_prefetch(posSec);
    }
    if (!off) resumeStep(d);
    is_playing = video_playing();
  } else if (is_playing && !waitingSource && !errorSource) {
    posSec += dt;
    // A live channel doesn't "end": the fallback clock running out at ~1h54
    // can't drop the state to paused with the broadcast still on air.
    if (posSec >= durationSec) { posSec = durationSec; if (!ehChannel()) is_playing = 0; }
  }

  if(withVideo&&video_ready()){int playing=video_playing();watchCheckpoint(watchPlaying&&!playing);watchPlaying=playing;}

  // POST-PLAYBACK: the next episode or the related titles, at the end of the
  // title.
  { const CatItem *ci = item();
    int eSeries = ci && !strcmp(ci->kind, "series");
    // A live channel has no "end": without the guard, the fallback clock would
    // cross 90% at ~1h42 of viewing and open the related panel in the middle of
    // programming.
    // Nor over a row the person is looking at: it comes up when they close it.
    if (!ehChannel() && !recap_holds() && !lengthOff() && (posplay_visible() || !deck_row_is_open()))
      posplay_update(dt, now, posSec, durationSec, eSeries, idx,
                        eSeries ? offerNext() : 0); }
  // END OF STREAM, whatever the end panel did (Roro, 1.5.35: "when an episode
  // ended nothing happened, it was stuck on the player"). 3 s after the stream
  // ends the player moves on by itself: the next episode when autoplay is on
  // and there is one, otherwise it leaves. A movie's related-titles panel is a
  // choice screen and stays; the queue hand-over is app.c's, at the end itself.
  { const CatItem *ci = item();
    int eSeries = ci && !strcmp(ci->kind, "series");
    int end_pos = withVideo && video_ready() && video_finished() && !leaving && !ehChannel() &&
              !waitingSource && !errorSource && !lengthOff();
    if (!end_pos) { endSince = 0; endHandled = 0; }
    else if (!endHandled) {
      if (!endSince) endSince = now ? now : 1;
      // The Up Next card on the ended stream runs its own short countdown
      // (or waits on "Still watching?"); with autoplay off it is only an
      // offer, and the player leaves as before.
      else if (now - endSince > 3000 &&
               !(posplay_visible() && (!eSeries || settings_next_auto()))) {
        const CatEp *px = eSeries && settings_next_auto() && !sleep_end_episode()
                          ? player_next_episode() : NULL;
        endHandled = 1;
        if (px) {
          printf("[player] end of stream: next episode S%dE%d\n", px->season, px->episode2);
          pedNextT = px->season; pedNextE = px->episode2;
        } else {
          printf("[player] end of stream: leaving the player\n");
          leaving = 1; askedQuit = 1;
        }
        fflush(stdout);
      }
    } }
  // With the panel on air the controls don't disappear: they're the owner's way
  // out.
  if (posplay_visible()) lastInput = now;

  // Paused, the controls stay. Hiding them would leave the user facing a still
  // frame with no clue that they were the one who paused.
  if (visible && is_playing && !player_loading() && !episodes_is_open() &&
      !stream_sheet_is_open() && !tracks_is_open() && now - lastInput > PLR_HIDES_MS) visible = 0;
  if (epT > 0 && !strstr(lineEp, " · ")) player_set_episode(epT, epE);

  // PAUSE PANEL. The condition is the translation of canShowPauseOverlay
  // (playerScreen.js:7299): paused, with an image on screen, with no sheet open
  // on top. `!player_loading()` covers the web's `loadingVisible` and
  // `!offerNext()` covers the next-episode card (:8241) — both are invitations
  // to an action, and an informative panel can't compete with them.
  //
  // `!posplay_visible()` doesn't come from the web: there post-playback is
  // another screen. Here both are bottom strips, post-playback draws AFTER
  // (further down this function) and would cover the info card. Pausing at the
  // end of an episode is common precisely because the countdown is running —
  // without this line the panel would rise invisible, behind it.
  //
  // `!panelSide` and the subtitle timing card: whatever was opened from the
  // controls stays until it is closed (Roro, 2026-12-23: the pause screen took
  // the Cast list away five seconds after pausing).
  //
  // `!scrubbing`: during a scrub the video is paused by the player, not because
  // the owner stopped to look. Without this condition the panel rose by itself
  // in the middle of a long scrub — the "component that appears when paused,
  // flickering" from the report.
  { int still = !is_playing && !scrubbing && !leaving && !errorSource &&
                !player_loading() &&
                !episodes_is_open() && !stream_sheet_is_open() &&
                !tracks_is_open() && !tracks_time_is_open() && !panelSide && !deck_row_is_open() &&
                !offerNext() && !posplay_visible();
    { // From a third of the way in, somebody is likely to want the next one as well.
      const CatEp *next = epT > 0 && durationSec > 60 && posSec > durationSec / 3 ? player_next_episode() : NULL;
      scene_cast_next(next ? next->season : 0, next ? next->episode2 : 0, durationSec); }
    scene_cast_step(now, is_open && !mini && !ehChannel() && (withVideo || !errorSource), still, visible, idx, epT, epE, player_pos_sec());
    pause_screen_update(dt, now, still, idx, lineEp); }
  // With the panel up the controls LEAVE the scene. This point has been both
  // ways: with the controls visible the owner found it worse and asked for the
  // original behaviour back, with the panel occupying the footer alone, only
  // anchored lower — where the bar would be. One place, one content.
  if (pause_screen_visible()) visible = 0;
  // The post-playback panel also takes the footer for itself. DOWN brings back
  // the controls (posplay_event answers 2), which is the documented way out.
  if (posplay_visible()) visible = 0;

  // In film light the list of sources lets the film through too, like the one of tracks.
  int covered = sheetIsOpen || (deckOn() && stream_sheet_is_open());
  anim = anim_spring(anim, visible && !covered && recap_shown() <= 0.0f ? 1.0f : 0.0f, dt,
                   visible ? NV_SPRING_FOCUS : NV_SPRING_BLUR);
  // With the controls fading, `cheio` does NOT go back to 1: the rest can't
  // reappear in the middle of the bar's fade-out. It only rises when someone
  // asked for the whole controls with them up.
  if (visible || soBar)
    full = anim_spring(full, soBar ? 0.0f : 1.0f, dt,
                      soBar ? NV_SPRING_BLUR : NV_SPRING_FOCUS);
  if (deckOn()) {
    DeckNow n = deckNow();
    const CatItem *c = item();
    int hush = n.seeking || pause_screen_visible() || posplay_visible();
    film_light_step(dt, c ? hero_art_url(c) : "", posSec, durationSec);
    deck_update(dt, now, &n);
    deckHush = anim_spring(deckHush, hush ? 1.0f : 0.0f, dt, NV_SPRING_FOCUS);
    { float top = posplay_visible() ? PLR_POSTERS_TOP : deck_subtitle_top();
      float missing = NV_SCREEN_H * .92f - (subStyle.pos2 - 5) * 4.32f - (top - 24.0f);
      subUpTarget = missing > 0.0f ? missing : 0.0f; }
  } else deckHush = 0.0f;
  for (int i = 0; i < PLR_NBTNS; i++) {
    float target = (visible && button == i) ? 1.0f : 0.0f;
    focusB[i] = anim_spring(focusB[i], target, dt,
                         target > focusB[i] ? NV_SPRING_FOCUS : NV_SPRING_BLUR);
  }
  { int posters = deckOn() && posplay_visible() && epT <= 0;
    float target = (visible || posters) && !covered ? subUpTarget : 0.0f;
    subUpA = anim_spring(subUpA, target, dt,
                         target > subUpA ? NV_SPRING_FOCUS : NV_SPRING_BLUR);
    if (subUpA < 0.25f && target <= 0.0f) subUpA = 0.0f; }
}

// hh:mm:ss only past one hour — "0:03:12" on a short episode reads as a
// formatting error, not as time.
static void fmtTime(char *b, size_t n, float sec, int negative) {
  if (sec < 0.0f) sec = 0.0f;
  int t = (int)(sec + 0.5f);
  int h = t / 3600, m = (t / 60) % 60, s = t % 60;
  const char *signal_ = negative ? "-" : "";
  if (h > 0) snprintf(b, n, "%s%d:%02d:%02d", signal_, h, m, s);
  else       snprintf(b, n, "%s%d:%02d", signal_, m, s);
}

// --- icons -----------------------------------------------------------------
// REAL FILES, from art/icones (the web app's .svg rasterized at 128px). Before,
// each glyph was built from primitives — play from a triangle, pause from two
// rectangles, subtitles from bars, aspect from four 3px lines — and each was an
// approximation of the original.
//
// The color still comes from here: gfx_icon draws with GFX_BRAND, which takes
// the shape from the file's ALPHA, so the same PNG serves dark over the white
// focus circle and light over the translucent circle.
static void iconFile(float cx, float cy, float a, float lum,
                         const char *name_str, float size) {
  GfxRect r = { cx - size * 0.5f, cy - size * 0.5f, size, size };
  gfx_icon(r, name_str, lum, lum, lum, a * 0.94f);
}

static void iconPlayPause(float cx, float cy, float a, int pause_, float lum) {
  iconFile(cx, cy, a, lum, pause_ ? "plr_pause_fill" : "plr_play_fill", 26.0f);
}

static void iconSubtitles(float cx, float cy, float a, float lum) {
  iconFile(cx, cy, a, lum, "legenda", PLR_ICON_H);
}

static void iconAudio(float cx, float cy, float a, float lum) {
  iconFile(cx, cy, a, lum, "audio", PLR_ICON_H);
}

static void iconAspect(float cx, float cy, float a, float lum) {
  iconFile(cx, cy, a, lum, "aspecto", PLR_ICON_H);
}

static const char *labelButton(int id) {
  switch (id) {
    case PLR_PLAY:       return is_playing ? i18n("Pause") : i18n("Reproduzir");
    case PLR_BACK10:   return i18n("Back 10 s");
    case PLR_ADVANCE10:  return i18n("Forward 10 s");
    case PLR_RESTART:    return i18n("Restart");
    case PLR_EPISODES:  return i18n("Episodes");
    case PLR_UP_NEXT:    return i18n("Up next");
    case PLR_CAST:     return i18n("Cast");
    case PLR_PLAYBACK: return i18n("Playback");
    case PLR_NEXT:       return i18n("Next episode");
    case PLR_SOURCES:     return i18n("Sources");
    case PLR_ASPECT:    return i18n("Aspect ratio");
    default:             return "";
  }
}
// Lucide drawings (deploy/app/art/icones/lucide-player), the same family the
// 1.6 row uses.
static const char *iconButton(int id) {
  switch (id) {
    case PLR_BACK10:   return "plr_back10";
    case PLR_ADVANCE10:  return "plr_fwd10";
    case PLR_RESTART:    return "plr_skip-back";
    case PLR_EPISODES:  return "plr_copy";
    case PLR_UP_NEXT:    return "plr_list-video";
    case PLR_CAST:     return "plr_users";
    case PLR_PLAYBACK: return "plr_sliders-horizontal";
    case PLR_NEXT:       return "plr_skip-forward";
    case PLR_SOURCES:     return "plr_cloud";
    case PLR_ASPECT:    return "plr_ratio";
    default:             return "";
  }
}

// FORMAT PILLS under the title, as in 1.6 ("4K", "HDR10", "🔈 Russian · Atmos
// 5.1"). They come from the STREAM, not from a constant: a badge that lies
// (Dolby Vision over an HDR10 pipeline, Atmos over stereo) is worse than none,
// because it is what the owner trusts to know they got the good version.
// Returns the count; *audioIdx gets the index of the audio pill or -1.
static int buildBadges(const char *badges[4], char res[16], char audio[64], int *audioIdx) {
  int n = 0;
  const VideoTrack *fa;
  res[0] = audio[0] = 0; *audioIdx = -1;
  if (video_width() >= 3840)      snprintf(res, 16, "4K");
  else if (video_width() >= 1900) snprintf(res, 16, "1080p");
  else if (video_width() >= 1270) snprintf(res, 16, "720p");
  if (res[0]) badges[n++] = res;
  // "Dolby Vision" only when the PIPELINE returned it: measured on this TV, a
  // MKV the addon announced as DV comes back HDR10.
  if (video_has_dolby_vision())               badges[n++] = "Dolby Vision";
  else if (!strcasecmp(video_hdr(), "HDR10")) badges[n++] = "HDR10";
#ifdef __EMSCRIPTEN__
  else {
    const Stream *source2 = stream_item(stream_current());
    const char *hdr = source2 ? badges_source_hdr(source2->badges) : NULL;
    if (hdr) badges[n++] = hdr;
  }
#endif
  // The playing audio track's own label ("Russian · Atmos 5.1").
  fa = video_n_audio() > 0 ? video_audio(video_audio_current()) : NULL;
  if (fa && fa->label2[0]) snprintf(audio, 64, "%s", fa->label2);
  else if (video_has_atmos()) snprintf(audio, 64, "Dolby Atmos");
  if (audio[0]) { *audioIdx = n; badges[n++] = audio; }
  return n;
}

static void drawBadges(float x, float yBase, float ac) {
  const char *badges[4]; char res[16], audio[64];
  int would, n = buildBadges(badges, res, audio, &would);
  for (int i = 0; i < n; i++) {
    TxtLine l = txt_line(TXT_PG_END, badges[i], 240, 241, 245, 255);
    float icon = i == would ? 24.0f : 0.0f, h = 42.0f;
    GfxRect r = { x, yBase - h, l.w + 28.0f + (icon > 0 ? icon + 6.0f : 0.0f), h };
    gfx_color(r, 0.5f, 0.10f, 0.11f, 0.13f, 0.55f * ac);
    gfx_ring(r, 0.5f, 1.5f, 1, 1, 1, 0.22f * ac);
    if (icon > 0)
      gfx_icon((GfxRect){ r.x + 12.0f, r.y + (h - icon) * 0.5f, icon, icon }, "plr_speaker", .94f, .94f, .96f, ac);
    txt_draw_alpha(l, r.x + 14.0f + (icon > 0 ? icon + 6.0f : 0.0f), r.y + (h - l.h) * 0.5f, ac);
    x += r.w + 10.0f;
  }
}

// SIDE PANEL (cast / playback): frosted glass on the right, over the video,
// like 1.6's sheets. UP/DOWN walk it, OK picks, BACK or LEFT close it.
//
// Smaller since 2026-12-06 (Roro: "many elements of the UI are too big"):
// 460 wide instead of 574, 76 px rows instead of 104, and the panel is only
// as tall as its list, anchored to the same bottom edge, so a short list no
// longer covers the clock.
#define PNL_BASE 856.0f   // bottom edge, above the control row
#define PNL_HMAX 740.0f
#define PNL_CAB   84.0f   // header band
#define PNL_FOOTER 56.0f  // key hint band
// Cast is the exception (Roro, 2026-12-23: "difficult to see"): it is read, not
// just picked from, so its faces and texts are a quarter larger.
typedef struct { float w, row, photo; TxtStyle title, name, sub, hint; } PanelSize;
static const PanelSize *panelSize(void) {
  static const PanelSize list = { 460.0f, 76.0f, 52.0f, TXT_CALLOUT, TXT_BODY, TXT_CAPTION, TXT_CAPTION2 };
  static const PanelSize cast = { 580.0f, 92.0f, 68.0f, TXT_PANEL_TITLE, TXT_PLR_PERSON, TXT_DET_SIN, TXT_DET_META2 };
  return panelSide == PNL_CAST ? &cast : &list;
}
// FILMOGRAPHY over the video (Roro, 2026-12-08): OK on a face in Cast opens
// this wider sheet in the same place: the person's photo, name and field,
// then their best-known titles as poster rows ("2009 · Claire Dunphy").
// Same data and order as the title page's person screen (person.c).
#define PES_PW    640.0f
#define PES_PX   (NV_SCREEN_W - 56.0f - PES_PW)
#define PES_PCAB  132.0f
#define PES_PLIN  104.0f
// A row in its two looks: the focused one comes in over the resting one, which
// leaves once it is covered.
static RevealFocus panelRow[64];
static void drawPanelRow(void (*row)(int, int, float, float), int i, float y, float a) {
  float f = reveal_focus(&panelRow[i % 64], i == panelFocus, SDL_GetTicks());
  if (f < 1.0f) row(i, 0, y, a);
  if (f > 0.0f) row(i, 1, y, a * f);
}
static void drawPersonRow(int i, int sel, float y, float a) {
  int ink = sel ? (int)(PLR_INK * 255.0f) : 240;
  GfxRect lin = { PES_PX + 14.0f, y, PES_PW - 28.0f, PES_PLIN - 8.0f };
  const char *po = person_credit_poster(i);
  GfxRect pr = { lin.x + 12.0f, lin.y + 6.0f, (lin.h - 12.0f) * 2.0f / 3.0f, lin.h - 12.0f };
  GLuint t2 = po[0] ? tex_get_larg(po, pr.w) : 0;
  char sub[120];
  if (sel) gfx_color(lin, 0.15f, 1, 1, 1, 0.95f * a);
  if (t2) {
    gfx_tex_aspect_current = tex_aspect(po);
    gfx_rect(pr, t2, GFX_SNAP, 0, 0, 0, 0.0f, 0, 0, 0, a);
    gfx_tex_aspect_current = 0.0f;
  } else {
    gfx_color(pr, 8.0f / pr.w, 0.2f, 0.21f, 0.24f, a);
    gfx_icon((GfxRect){ pr.x + (pr.w - 26.0f) * 0.5f, pr.y + (pr.h - 26.0f) * 0.5f, 26.0f, 26.0f },
              "plr_list-video", 0.8f, 0.8f, 0.84f, a);
  }
  { const char *year = person_credit_year(i), *pap = person_credit_role(i);
    const char *kind = !strcmp(person_credit_kind(i), "tv") ? i18n("TV Show") : i18n("Filme");
    const char *seen = known_seen_text(person_credit_kind(i), person_credit_tmdb(i));
    snprintf(sub, sizeof sub, "%s%s%s%s%s%s%s", seen, seen[0] ? "  \xc2\xb7  " : "", year, year[0] ? "  \xc2\xb7  " : "", kind,
             pap[0] ? "  \xc2\xb7  " : "", pap); }
  { TxtLine nm = txt_line_cut(TXT_PLR_PERSON, person_credit_title(i), ink, ink, ink, 255,
                                  lin.w - pr.w - 48.0f);
    TxtLine sb = txt_line_cut(TXT_DET_SIN, sub, sel ? ink : 190, sel ? ink : 192,
                                  sel ? ink : 198, 255, lin.w - pr.w - 48.0f);
    float ty = lin.y + (lin.h - nm.h - 4.0f - sb.h) * 0.5f;
    txt_draw_alpha(nm, pr.x + pr.w + 20.0f, ty, a);
    txt_draw_alpha(sb, pr.x + pr.w + 20.0f, ty + nm.h + 4.0f, a * (sel ? 1.0f : 0.85f)); }
}
static void drawPanelPerson(float a) {
  int n = person_n_credits(), vis = (int)((PNL_HMAX - PES_PCAB - PNL_FOOTER) / PES_PLIN);
  int lines = n > 0 ? (n < vis ? n : vis) : 1;
  float pH = PES_PCAB + PNL_FOOTER + (float)lines * PES_PLIN + 8.0f;
  float pY = PNL_BASE - pH, y;
  GfxRect r = { PES_PX, pY, PES_PW, pH };
  if (panelFocus >= n) panelFocus = n > 0 ? n - 1 : 0;
  if (panelFocus < panelTop) panelTop = panelFocus;
  if (panelFocus >= panelTop + vis) panelTop = panelFocus - vis + 1;
  gfx_color(r, 24.0f / r.w, 0.06f, 0.065f, 0.075f, 0.80f * a);
  gfx_color(r, 24.0f / r.w, 0.80f, 0.82f, 0.88f, 0.10f * a);
  gfx_ring(r, 24.0f / r.w, 1.5f, 1, 1, 1, 0.20f * a);

  { const char *ft = person_photo();
    GfxRect av = { PES_PX + 28.0f, pY + 24.0f, 84.0f, 84.0f };
    GLuint t = ft[0] ? tex_get_larg(ft, av.w) : 0;
    char sub[96];
    if (t) {
      gfx_tex_aspect_current = tex_aspect(ft);
      gfx_rect(av, t, GFX_AVATAR, 0, 0, 0, 0.0f, 0, 0, 0, a);
      gfx_tex_aspect_current = 0.0f;
    } else {
      gfx_color(av, 0.5f, 0.2f, 0.21f, 0.24f, a);
      gfx_icon((GfxRect){ av.x + 24.0f, av.y + 24.0f, 36.0f, 36.0f }, "plr_users", 0.8f, 0.8f, 0.84f, a);
    }
    snprintf(sub, sizeof sub, "%s%s%s", i18n("Filmography"),
             person_area()[0] ? "  \xc2\xb7  " : "", person_area()[0] ? i18n(person_area()) : "");
    { TxtLine nm = txt_line_cut(TXT_PANEL_TITLE, person_name(), 246, 246, 248, 255,
                                    PES_PW - av.w - 84.0f);
      TxtLine sb = txt_line(TXT_DET_SIN, sub, 190, 192, 198, 255);
      float ty = av.y + (av.h - nm.h - 6.0f - sb.h) * 0.5f;
      txt_draw_alpha(nm, av.x + av.w + 22.0f, ty, a);
      txt_draw_alpha(sb, av.x + av.w + 22.0f, ty + nm.h + 6.0f, a); } }

  y = pY + PES_PCAB;
  if (n == 0) {
    int st = person_state();
    TxtLine l = txt_line(TXT_DET_SIN, st == 0 ? "Loading filmography…"
                                     : st < 0 ? "Could not load the filmography."
                                              : "No titles found.",
                           190, 192, 198, 255);
    txt_draw_alpha(l, PES_PX + 28.0f, y + (PES_PLIN - l.h) * 0.5f, a);
  }
  for (int i = panelTop; i < n && i < panelTop + vis; i++, y += PES_PLIN) {
    drawPanelRow(drawPersonRow, i, y, a);
  }
  { TxtLine d = txt_line(TXT_DET_META2, "Back   Cast", 190, 192, 198, 255);
    txt_draw_alpha(d, PES_PX + 28.0f, pY + pH - 40.0f, a); }
}

static void drawSideRow(int i, int sel, float y, float a) {
  const CatItem *ci = cat_item(idx);
  int ink = sel ? (int)(PLR_INK * 255.0f) : 240;
  const PanelSize *z = panelSize();
  GfxRect lin = { NV_SCREEN_W - 56.0f - z->w + 14.0f, y, z->w - 28.0f, z->row - 8.0f };
  if (sel) gfx_color(lin, 0.15f, 1, 1, 1, 0.95f * a);
  if (panelSide == PNL_CAST && i == castHeader()) {
    TxtLine h = txt_line(z->sub, i18n("Guest stars"), 190, 192, 198, 255);
    txt_draw_alpha(h, lin.x + 12.0f, lin.y + lin.h - h.h - 6.0f, a);
  } else if (panelSide == PNL_CAST && ci) {
    int g = i > ci->nCast ? i - ci->nCast - 1 : -1;
    const char *nameP = g >= 0 ? guests[g].name_str : ci->cast[i].name_str;
    const char *roleP = g >= 0 ? guests[g].role : ci->cast[i].role;
    const char *photo = g >= 0 ? (guests[g].photo[0] ? guests[g].photo : NULL)
                              : ci->cast[i].photo[0] ? ci->cast[i].photo : NULL;
    GfxRect av = { lin.x + 12.0f, lin.y + (lin.h - z->photo) * 0.5f, z->photo, z->photo };
    float larg = lin.w - av.w - 48.0f;
    char with[280];
    const char *from = known_from_text(g >= 0 ? guests[g].tmdb : ci->cast[i].tmdb, ci, roleP);
    if (from[0]) { snprintf(with, sizeof with, "%s%s%s", from, roleP[0] ? "  \xc2\xb7  " : "", roleP); roleP = with; }
    GLuint t2 = photo ? tex_get_larg(photo, av.w) : 0;
    if (t2) {
      gfx_tex_aspect_current = tex_aspect(photo);
      gfx_rect(av, t2, GFX_AVATAR, 0, 0, 0, 0.0f, 0, 0, 0, a);
      gfx_tex_aspect_current = 0.0f;
    } else {
      gfx_color(av, 0.5f, 0.2f, 0.21f, 0.24f, a);
      gfx_icon((GfxRect){ av.x + av.w * 0.25f, av.y + av.w * 0.25f, av.w * 0.5f, av.w * 0.5f }, "plr_users",
                0.8f, 0.8f, 0.84f, a);
    }
    { TxtLine nm = txt_line_cut(z->name, nameP, ink, ink, ink, 255, larg);
      TxtLine pp = txt_line_cut(z->sub, roleP,
                                    sel ? ink : 190, sel ? ink : 192, sel ? ink : 198, 255, larg);
      float block = nm.h + 4.0f + (roleP[0] ? pp.h : 0.0f);
      float ty = lin.y + (lin.h - block) * 0.5f;
      txt_draw_alpha(nm, av.x + av.w + 20.0f, ty, a);
      if (roleP[0])
        txt_draw_alpha(pp, av.x + av.w + 20.0f, ty + nm.h + 4.0f, a * (sel ? 1.0f : 0.85f)); }
  } else if (panelSide == PNL_QUEUE) {
    int o[QUEUE_MAX], m = queueOthers(o), k = i < m ? cat_index_by_imdb(queue_item(o[i])->imdb) : -1;
    const QueueItem *f = i < m ? queue_item(o[i]) : NULL;
    const CatItem *fc = k >= 0 ? cat_item(k) : NULL;
    const char *art_img = fc ? (fc->poster[0] ? fc->poster : fc->backdrop[0] ? fc->backdrop : NULL) : NULL;
    GfxRect pr = { lin.x + 12.0f, lin.y + 6.0f, 40.0f, lin.h - 12.0f };
    GLuint t2 = art_img ? tex_get_larg(art_img, pr.w) : 0;
    if (!f) return;
    if (t2) {
      gfx_tex_aspect_current = tex_aspect(art_img);
      gfx_rect(pr, t2, GFX_SNAP, 0, 0, 0, 0.0f, 0, 0, 0, a);
      gfx_tex_aspect_current = 0.0f;
    } else {
      gfx_color(pr, 8.0f / pr.w, 0.2f, 0.21f, 0.24f, a);
      gfx_icon((GfxRect){ pr.x + 14.0f, pr.y + (pr.h - 28.0f) * 0.5f, 28.0f, 28.0f }, "plr_list-video",
                0.8f, 0.8f, 0.84f, a);
    }
    { TxtLine nm = txt_line_cut(TXT_BODY, f->title_text[0] ? f->title_text : f->imdb, ink, ink, ink, 255,
                                    lin.w - 100.0f);
      TxtLine tp = txt_line(TXT_CAPTION, !strcmp(f->kind, "series") ? i18n("TV Show") : i18n("Filme"),
                              sel ? ink : 190, sel ? ink : 192, sel ? ink : 198, 255);
      float ty = lin.y + (lin.h - nm.h - 4.0f - tp.h) * 0.5f;
      txt_draw_alpha(nm, pr.x + pr.w + 20.0f, ty, a);
      txt_draw_alpha(tp, pr.x + pr.w + 20.0f, ty + nm.h + 4.0f, a * (sel ? 1.0f : 0.85f)); }
  } else if (panelSide == PNL_ASPECT) {
    int o[PLR_ASP_N], m = aspectList(o);
    if (i >= m) return;
    { TxtLine l = txt_line(TXT_BODY, i18n(player_aspect_label(o[i])), ink, ink, ink, 255);
      txt_draw_alpha(l, lin.x + 24.0f, lin.y + (lin.h - l.h) * 0.5f, a); }
    if (o[i] == aspect) {
      float c = ink / 255.0f;
      gfx_icon((GfxRect){ lin.x + lin.w - 50.0f, lin.y + (lin.h - 26.0f) * 0.5f, 26.0f, 26.0f },
                "check", c, c, c, a);
    }
  } else if (panelSide == PNL_PLAYBACK) {
    char rot[64];
    int marked;
    if (i < VEL_N) {
      snprintf(rot, sizeof rot, i18n("Speed %.3gx"), VEL_OPTIONS[i]);
      marked = fabs(video_speed_current() - VEL_OPTIONS[i]) < 0.01;
    } else if (i == VEL_N) {
      snprintf(rot, sizeof rot, "%s", sleep_label(SDL_GetTicks()));
      marked = sleep_on();
    } else {
      snprintf(rot, sizeof rot, "%s", i18n("Technical info"));
      marked = statsVisible;
    }
    { TxtLine l = txt_line(TXT_BODY, rot, ink, ink, ink, 255);
      txt_draw_alpha(l, lin.x + 24.0f, lin.y + (lin.h - l.h) * 0.5f, a); }
    if (marked) {
      float c = ink / 255.0f;
      gfx_icon((GfxRect){ lin.x + lin.w - 50.0f, lin.y + (lin.h - 26.0f) * 0.5f, 26.0f, 26.0f },
                "check", c, c, c, a);
    }
  }
}
static void drawPanelContent(float a) {
  const PanelSize *z = panelSize();
  int n = (updateGuests(), panelSideN()), vis = (int)((PNL_HMAX - PNL_CAB - PNL_FOOTER) / z->row);
  float x = NV_SCREEN_W - 56.0f - z->w, y;
  float pH = PNL_CAB + PNL_FOOTER + (float)(n < vis ? n : vis) * z->row + 8.0f;
  float pY = PNL_BASE - pH;
  GfxRect r = { x, pY, z->w, pH };
  if (panelSide == PNL_PERSON) { drawPanelPerson(a); return; }
  if (!panelSide || n <= 0) return;
  if (panelFocus < panelTop) panelTop = panelFocus;
  if (panelFocus >= panelTop + vis) panelTop = panelFocus - vis + 1;
  gfx_color(r, 24.0f / r.w, 0.06f, 0.065f, 0.075f, 0.72f * a);
  gfx_color(r, 24.0f / r.w, 0.80f, 0.82f, 0.88f, 0.10f * a);
  gfx_ring(r, 24.0f / r.w, 1.5f, 1, 1, 1, 0.20f * a);
  { TxtLine t = txt_line(z->title, panelSide == PNL_CAST ? i18n("Cast")
                                         : panelSide == PNL_QUEUE ? i18n("Up next")
                                         : panelSide == PNL_ASPECT ? i18n("Aspect ratio")
                                                                 : i18n("Playback"),
                           246, 246, 248, 255);
    txt_draw_alpha(t, x + 28.0f, pY + (PNL_CAB - t.h) * 0.5f, a); }
  y = pY + PNL_CAB;
  for (int i = panelTop; i < n && i < panelTop + vis; i++, y += z->row) {
    drawPanelRow(drawSideRow, i, y, a);
  }
  { TxtLine d = txt_line(z->hint, panelSide == PNL_QUEUE
                             ? i18n("OK   Watch now · Back   Close")
                             : panelSide == PNL_PLAYBACK || panelSide == PNL_ASPECT
                             ? i18n("OK   Choose · Back   Close")
                             : panelSide == PNL_CAST
                             ? i18n("OK   Filmography · Back   Close")
                             : i18n("Back   Close"), 190, 192, 198, 255);
    txt_draw_alpha(d, x + 28.0f, pY + pH - 40.0f, a); }
}

// The panel fades in and out, and one that takes the place of another waits for it
// to leave: the one leaving keeps its rows.
static void drawPanelSide(float a) {
  static int shown, focus, top;
  static float k;
  static Uint32 last;
  Uint32 now = SDL_GetTicks();
  float ms = (float)(now - last);
  int side = panelSide, f = panelFocus, t = panelTop;
  if (anim_policy_reduced || !last || ms > 400.0f) { shown = side; k = 1.0f; }
  if (ms > 33.0f) ms = 33.0f;
  last = now;
  if (shown != side) {
    k -= ms / 100.0f;
    if (!shown || k <= 0.0f) { shown = side; k = 0.0f; }
  }
  if (!shown) return;
  if (shown == side) {
    k = anim_clamp(k + ms / 140.0f, 0.0f, 1.0f);
    drawPanelContent(a * anim_smooth(k));
    focus = panelFocus; top = panelTop;
    return;
  }
  panelSide = shown; panelFocus = focus; panelTop = top;
  drawPanelContent(a * anim_smooth(k));
  panelSide = side; panelFocus = f; panelTop = t;
}

// A circular transport button: translucent when idle, in the theme color when
// focused, and the glyph always with the right contrast against its background.
static void buttonCircle(float cx, float cy, float f, float a, int sel) {
  float d = PLR_BTN_D * (1.0f + 0.03f * f);
  GfxRect r = { cx - d * 0.5f, cy - d * 0.5f, d, d };
  if (sel) surfaceFocusPlayer(r, 0.5f, f, 0.96f * a);
}

static float widthPill(const char *label2) {
  TxtLine l = txt_line(TXT_PG_CLOCK, label2, 255, 255, 255, 255);
  return (float)l.w + PLR_BTN_D + 22.0f;
}

static void buttonPill(float x, float cy, float w, float f, float a) {
  GfxRect r = { x, cy - PLR_BTN_D * 0.5f, w, PLR_BTN_D };
  if (f < 1.0f) gfx_color(r, 0.5f, 1.0f, 1.0f, 1.0f, 0.17f * a * (1.0f - f));
  if (f > 0.0f) surfaceFocusPlayer(r, 0.5f, f, 0.96f * a * f);
}
// How much each button is THE one: the pill closes as the next one opens.
static RevealFocus btnFocus[PLR_NBTNS];

static void colorSubtitle(int i,int *r,int *g,int *b){
  static const unsigned char c[VIDEO_SUB_NCORES][3]={
    {255,255,255},{255,222,48},{64,224,112},{78,156,255},{255,80,80},{18,18,18}};
  if(i<0||i>=VIDEO_SUB_NCORES)i=0;*r=c[i][0];*g=c[i][1];*b=c[i][2];
}
// DIMMER SUBTITLES ON HDR (1.6.22, setting off by default). On an OLED in HDR
// the graphics plane's full white sits far above the picture's own white and
// glares; 72 % brings it close to the picture. Text subtitles only: picture
// (PGS) subtitles keep the disc's own levels.
static int subtitleHdrSmooth(void){
  const char *h;
  if(!settings_subtitle_hdr_smooth()) return 0;
  if(video_has_dolby_vision()) return 1;
  h=video_hdr();
  return h && h[0] && strcasecmp(h,"none") && strcasecmp(h,"SDR");
}
// DIMMER CONTROLS ON HDR (1.6.24, NuvioTV 1.1.0, on by default): the same
// glare as the subtitles, but for the whole control layer. 0.75 keeps the
// white focus pill readable while taking the edge off on an OLED in HDR.
#define PLR_HDR_UI 0.75f
static int controlsHdr(void){
  const char *h;
  if(!settings_controls_hdr()) return 0;
  if(video_has_dolby_vision()) return 1;
  h=video_hdr();
  return h && h[0] && strcasecmp(h,"none") && strcasecmp(h,"SDR");
}
float player_hdr_dim(void){ return controlsHdr() ? PLR_HDR_UI : 1.0f; }
static void smoothHdr(int *r,int *g,int *b){
  if(!subtitleHdrSmooth()) return;
  *r=*r*72/100; *g=*g*72/100; *b=*b*72/100;
}

// An ASS block on screen: who rules what.
// size, weight, shadow, opacity, background -> ALWAYS the person (accessibility)
// color  -> the file, unless the person changed the color (PLR_SUB_COLOR) place
// -> the file's \pos / \an; without them, the sheet's position. \pos comes in the
// header's PlayResX/PlayResY and becomes screen pixels by rule of three. The ASS
// anchor is libass's: 1-3 bottom, 4-6 middle, 7-9 top; 1/4/7 left, 2/5/8 center,
// 3/6/9 right.
#define SUB_LINES_MAX 6
#define SUB_WIDTH_MAX 1492.f
typedef struct { TxtLine color[SUB_LINES_MAX], border[SUB_LINES_MAX]; int n; float w, h, lineH; } SubBlock;

static void addLineSubtitle(SubBlock *bl, TxtStyle est, const char *line,
                                  int r, int g, int b, TxtFamily fam, int enf) {
  if (!*line || bl->n >= SUB_LINES_MAX) return;
  bl->color[bl->n] = txt_line_cut_emphasis(est, line, r, g, b, 255,
                                         SUB_WIDTH_MAX, fam, enf);
  bl->border[bl->n] = subStyle.border
    ? txt_line_shadow_emphasis(est, line, SUB_WIDTH_MAX, fam, enf)
    : (TxtLine){0};
  if (bl->color[bl->n].w > bl->w) bl->w = bl->color[bl->n].w;
  if (bl->color[bl->n].h > bl->lineH * 1.15f) bl->lineH = bl->color[bl->n].h;
  bl->n++;
}

// SRT and the text delivered by the native player often carry fixed breaks for
// another screen width. Joining the same line of dialogue lets this overlay's
// real width decide where to break; a new line marked by a dash stays on its
// own line. Positioned ASS keeps the author's layout.
static int newSpeechSubtitle(const char *s) {
  return (s[0] == '-' && s[1] == ' ') ||
         (!strncmp(s, "\xe2\x80\x93", 3) && s[3] == ' ') ||
         (!strncmp(s, "\xe2\x80\x94", 3) && s[3] == ' ');
}

static void joinLinesSubtitle(const char *src, char *dst, size_t capacity) {
  size_t n = 0;
  while (*src && n + 1 < capacity) {
    if (*src == '\n' || *src == '\r') {
      while (*src == '\n' || *src == '\r' || *src == ' ' || *src == '\t') src++;
      if (n && *src) dst[n++] = newSpeechSubtitle(src) ? '\n' : ' ';
    } else if (*src == ' ' || *src == '\t') {
      if (n && dst[n-1] != ' ' && dst[n-1] != '\n') dst[n++] = ' ';
      src++;
    } else dst[n++] = *src++;
  }
  while (n && (dst[n-1] == ' ' || dst[n-1] == '\n')) n--;
  dst[n] = 0;
}

// If a line doesn't fit on one row, splits near the middle. The previous greedy
// cut could leave a second row with only one or two words.
static void balanceSubtitle(char *text, TxtStyle est, TxtFamily fam, int enf,
                              int hadBreaks) {
  char *best = NULL;
  float diff = SUB_WIDTH_MAX;
  // Text that already had breaks keeps two rows when the line is long; for a
  // line written on one row, it only breaks if it exceeds the safe area.
  float limitOne = hadBreaks ? 1050.f : SUB_WIDTH_MAX;
  if (strchr(text, '\n') || txt_measure_emphasis(est, text, fam, enf) <= limitOne)
    return;
  for (char *p = strchr(text, ' '); p; p = strchr(p + 1, ' ')) {
    float left, right, d;
    *p = 0;
    left = txt_measure_emphasis(est, text, fam, enf);
    right = txt_measure_emphasis(est, p + 1, fam, enf);
    *p = ' ';
    if (left > SUB_WIDTH_MAX || right > SUB_WIDTH_MAX) continue;
    d = left > right ? left - right : right - left;
    if (d < diff) { diff = d; best = p; }
  }
  if (best) *best = '\n';
}

static void buildBlock(const SubtitleCue *c, TxtStyle est, int r, int g, int b, SubBlock *bl) {
  char text[768], *line, *saves;
  TxtFamily fam = subStyle.source2 >= 0 && subStyle.source2 < TXT_FAMILY_N
                 ? (TxtFamily)subStyle.source2 : TXT_FAMILY_NETFLIX;
  int enf = ((subStyle.bold_on || c->bold_on) ? TXT_ENF_BOLD : 0) |
            (c->italic_on ? TXT_ENF_ITALIC : 0);
  bl->n = 0; bl->w = 0; bl->h = 0;
  // In Enhanced webOS the sheet uses 4.4vh at 100% and line-height 1.2, no gap.
  bl->lineH = 48.f * (50 + (est - TXT_SUB_50) * 10) / 100.f * 1.2f;
  if (c->an == 0 && c->resX == 0.f && c->resY == 0.f) {
    joinLinesSubtitle(c->text, text, sizeof text);
    balanceSubtitle(text, est, fam, enf, strchr(c->text, '\n') != NULL);
  } else snprintf(text, sizeof text, "%s", c->text);
  line = strtok_r(text, "\n", &saves);
  while (line && bl->n < SUB_LINES_MAX) {
    char current[768] = "", candidate[768];
    char *word, *savesWord;
    word = strtok_r(line, " \t", &savesWord);
    while (word && bl->n < SUB_LINES_MAX) {
      snprintf(candidate, sizeof candidate, "%s%s%s", current,
               *current ? " " : "", word);
      if (*current && txt_measure_emphasis(est, candidate, fam, enf) > SUB_WIDTH_MAX) {
        addLineSubtitle(bl, est, current, r, g, b, fam, enf);
        snprintf(current, sizeof current, "%s", word);
      } else snprintf(current, sizeof current, "%s", candidate);
      word = strtok_r(NULL, " \t", &savesWord);
    }
    addLineSubtitle(bl, est, current, r, g, b, fam, enf);
    line = strtok_r(NULL, "\n", &saves);
  }
  bl->h = bl->n * bl->lineH;
}

// Where the bottom of the subtitles is: 8vh from the edge, also with controls open.
// Same offset as Enhanced: each 5 points rises 2vh (21.6 px at 1080).
static float subBase(void) { return NV_SCREEN_H * .92f - (subStyle.pos2 - 5) * 4.32f; }

static void drawBlock(const SubBlock *bl, float x0, float y,
                          float alphaText, float alphaShadow, int aligns) {
  int i;
  for (i = 0; i < bl->n; i++) {
    TxtLine l = bl->color[i];
    // alinha: 0 esquerda (x0 e a borda esquerda), 1 centro (x0 e o centro),
    // 2 direita (x0 e a borda direita).
    float x = aligns == 0 ? x0 : aligns == 1 ? x0 - l.w * .5f : x0 - l.w;
    float yy = y + (bl->lineH - l.h) * .5f;
    if (subStyle.bg) { float fa = subStyle.bg * .25f * alphaShadow; gfx_color((GfxRect){x-4,y,l.w+8,bl->lineH},0,0,0,0,fa); }
    if (bl->border[i].tex) {
      // The shadow has its own alpha on the web; the person's opacity only
      // affects the light glyph. The texture already contains the three blurred
      // layers.
      txt_draw_alpha(bl->border[i], x-20, yy-20, alphaShadow);
    }
    txt_draw_alpha(l, x, yy, alphaText); y += bl->lineH;
  }
}

// CLEANS the text AVPlay delivers in onsubtitlechange (#122): SRT comes with
// <i>, <b>, <font ...> and <br>; ASS with {\\tags} and \\N. The overlay draws
// plain text, line by line. Exposed for the regression test.
void player_clear_subtitle_native(char *s) {
  char *r = s, *w = s;
  while (*r) {
    if (*r == '<') {
      if (!strncasecmp(r, "<br", 3)) *w++ = '\n';
      while (*r && *r != '>') r++;
      if (*r) r++;
    } else if (*r == '{' && r[1] == '\\') {
      while (*r && *r != '}') r++;
      if (*r) r++;
    } else if (*r == '\\' && (r[1] == 'N' || r[1] == 'n')) { *w++ = '\n'; r += 2; }
    else if (*r == '\\' && r[1] == 'h') { *w++ = ' '; r += 2; }
    else if (*r == '\r') r++;
    else if (!strncmp(r, "&amp;", 5)) { *w++ = '&'; r += 5; }
    else if (!strncmp(r, "&lt;", 4))  { *w++ = '<'; r += 4; }
    else if (!strncmp(r, "&gt;", 4))  { *w++ = '>'; r += 4; }
    else if (!strncmp(r, "&quot;", 6)) { *w++ = '"'; r += 6; }
    else *w++ = *r++;
  }
  *w = 0;
  // No empty lines at the ends: a trailing "\n" would become a taller block.
  while (w > s && (w[-1] == '\n' || w[-1] == ' ')) *--w = 0;
  r = s; while (*r == '\n' || *r == ' ') r++;
  if (r != s) memmove(s, r, strlen(r) + 1);
}

int player_text_subtitle_native(char *dst, int size) {
  if (!video_subtitle_native(dst, size)) return 0;
  player_clear_subtitle_native(dst);
  return dst[0] != 0;
}

/* The C9's uMS limits font and scale. OpenSubtitles goes through this SDL/GLES
 * overlay, exactly like the web app's HTML overlay. Since #92 it also
 * draws ASS: several blocks at the same time, each in its place. */
/* Where the video is IN THIS frame — that's where the ASS is composed: the
 * file's signs are positioned over the image, not the screen. Follows the same
 * path as the hardware plane: thumbnail, window animation, aspect mode
 * (including the virtual rectangle that goes past the screen on zoom) and the
 * credits panel shrink. Without the frame's dimensions, the whole screen. */
static PlrRect areaVideoSubtitle(void) {
  PlrRect r = { 0.0f, 0.0f, NV_SCREEN_W, NV_SCREEN_H }, d, o;
  if (video_width() < 2 || video_height() < 2) return r;
  if (mini) return miniDest();
  if (janActive) return janNow;
  r = aspectRect(aspect);
  if (shrinks > 0.999f) return r;
  d = aspectVisible(aspect);
  o = destWithIndent(d);
  r.x = o.x + (r.x - d.x) * shrinks;
  r.y = o.y + (r.y - d.y) * shrinks;
  r.w *= shrinks; r.h *= shrinks;
  return r;
}

/* Sheet size applied to ASS: 100% uses the app's base for dialogue; the rest
 * scales along with the special events that keep the file's style. */
static double scaleSourceAss(void) {
  int pct = subStyle.size2;
  if (pct < 50) pct = 50;
  if (pct > 200) pct = 200;
  return pct / 100.0;
}

static void drawSubtitleExternal(void){
  // The embedded track is drawn here from its extracted windows. Only when the
  // app cannot get them, or is late, the TV draws it instead, never both.
  subtitle_pump();
  // PGS (Blu-ray image subtitles): the TV does not list them, the app decodes
  // them (subtitle_engine.c -> imgsub) and draws the bitmaps over the picture.
  // The size setting does not apply (it is a picture); opacity and delay do.
  if (subtitle_engine_image()) {
    PlrRect area = areaVideoSubtitle();
    area.y -= subUpA;   // picture subtitles rise with the text ones
    float alpha = (subStyle.opacity==3?.25f:subStyle.opacity==2?.5f:
                   subStyle.opacity==1?.75f:1.f) * entry;
    imgsub_draw(subtitle_engine_image_owner(), player_sub_time_file(posSubtitle()),
                    area.x, area.y, area.w, area.h, alpha);
    return;
  }
  imgsub_gl_clear();
  if (tracks_subtitle_embedded_in_tv()) return;
  /* Full ASS: libass keeps the composition of signs and effects, but dialogue
   * gets the same style as the SRT overlay. */
  int r, g, b;
  ass_render_apply_invalidation();
  colorSubtitle(subStyle.color, &r, &g, &b);
  smoothHdr(&r, &g, &b);
  ass_render_set_style(subStyle.bold_on, subStyle.border != 0,
                           (r << 16) | (g << 8) | b,
                           subStyle.bg, subStyle.pos2);
  ass_render_set_color(0, 0, 0, 0);
  if (ass_render_active()) {
    PlrRect area = areaVideoSubtitle();
    float alpha = (subStyle.opacity==3?.25f:subStyle.opacity==2?.5f:
                   subStyle.opacity==1?.75f:1.f) * entry;
    ass_render_set_layout(area.x, area.y, area.w, area.h,
                             video_width(), video_height(), scaleSourceAss());
    ass_render_draw(player_sub_time_file(posSubtitle()), 0, alpha,
                        0, 0, NV_SCREEN_W, NV_SCREEN_H);
    return;
  }
  SubtitleCue cues[SUBTITLE_SIMULTANEOUS];
  int n = subtitle_cues(player_sub_time_file(posSubtitle()), 0, cues, SUBTITLE_SIMULTANEOUS), i;
  // Without an external subtitle, the EMBEDDED one the native player doesn't
  // draw (#122):
  // the same overlay, with the same style sheet of the person.
  if (n <= 0 && subtitle_state() == SUB_OFF && withVideo && player_text_subtitle_native(cues[0].text, sizeof cues[0].text)) {
    cues[0].start = cues[0].end_pos = 0; cues[0].an = 0; cues[0].bold_on = cues[0].italic_on = 0;
    cues[0].color = -1; cues[0].posX = cues[0].posY = -1.f; cues[0].resX = cues[0].resY = 0.f;
    cues[0].order = 0;
    n = 1;
  }
  if (n <= 0) return;
  int pct=subStyle.size2;if(pct<50)pct=50;if(pct>200)pct=200;pct=(pct/10)*10;
  TxtStyle est=(TxtStyle)(TXT_SUB_50+(pct-50)/10);colorSubtitle(subStyle.color,&r,&g,&b);
  float alpha=(subStyle.opacity==3?.25f:subStyle.opacity==2?.5f:subStyle.opacity==1?.75f:1.f)*entry;
  // The "normal" stack (no \pos and no \an, or \an 2): stacks bottom to top
  // from the sheet's base, as SRT always did.
  float base=subBase();
  base-=subUpA;                    // clear of the controls while they show
  float baseTop = 80.f;             // \an8 stack (signs), top to bottom
  float baseMiddle = NV_SCREEN_H * .5f;
  for (i = 0; i < n; i++) {
    const SubtitleCue *c = &cues[i];
    SubBlock bl;
    int cr = r, cg = g, cb = b;
    int an = c->an > 0 && c->an <= 9 ? c->an : 2;
    int aligns = (an - 1) % 3;        // 0 esq, 1 centro, 2 dir
    int queue   = (an - 1) / 3;        // 0 base, 1 meio, 2 topo
    if (c->color >= 0 && !player_sub_style_played(PLR_SUB_COLOR)) { cr = (c->color >> 16) & 255; cg = (c->color >> 8) & 255; cb = c->color & 255; }
    smoothHdr(&cr, &cg, &cb);
    buildBlock(c, est, cr, cg, cb, &bl);
    if (!bl.n) continue;
    if (c->posX >= 0.f && c->posY >= 0.f && c->resX > 0.f && c->resY > 0.f) {
      // \pos: o ponto e a ANCORA do bloco (libass): x conforme alinha, y a
      // base/meio/topo do bloco conforme a fila.
      float x = c->posX * NV_SCREEN_W / c->resX, y = c->posY * NV_SCREEN_H / c->resY;
      float yTop = queue == 0 ? y - bl.h : queue == 1 ? y - bl.h * .5f : y;
      if (yTop < 0) yTop = 0; if (yTop + bl.h > NV_SCREEN_H) yTop = NV_SCREEN_H - bl.h;
      drawBlock(&bl, x, yTop, alpha, entry, aligns);
      continue;
    }
    { float margin = 60.f;
      float x = aligns == 0 ? margin : aligns == 1 ? NV_SCREEN_W * .5f : NV_SCREEN_W - margin;
      if (queue == 2)      { drawBlock(&bl, x, baseTop, alpha, entry, aligns); baseTop += bl.h; }
      else if (queue == 1) { drawBlock(&bl, x, baseMiddle - bl.h * .5f, alpha, entry, aligns); baseMiddle += bl.h; }
      else                { base -= bl.h; drawBlock(&bl, x, base, alpha, entry, aligns); } }
  }
}

void player_sub_preview(float cx, const char *text) {
  static const float ALPHA[] = { 1.f, .75f, .5f, .25f };
  const VideoSubtitleStyle *e = player_sub_style();
  SubtitleCue c = {0};
  SubBlock bl;
  int r, g, b;
  snprintf(c.text, sizeof c.text, "%s", text);
  colorSubtitle(e->color, &r, &g, &b);
  buildBlock(&c, (TxtStyle)(TXT_SUB_50 + (e->size2 - 50) / 10), r, g, b, &bl);
  drawBlock(&bl, cx, subBase() - bl.h, ALPHA[e->opacity & 3], 1.f, 1);
}

// POINTER (#99). The targets touch the SAME variables as the arrows (button,
// barFocus, skipFocus) and all wake the controls: moving the hand over the
// video is the "touch" that raises the bar. Clicking the video (outside the
// controls) is the hidden-controls OK: Play/Pause.
static float barPtrX, barPtrW = NV_SCREEN_W;
static int pointerNoPlayer(void) {
  return pointer_active() && is_open && !leaving &&
         !posplay_visible() && !pause_screen_visible();
}
static void pointerWake(int a, int b) { (void)a; (void)b; soBar = 0; wake(); }
static void pointerPlayPause(int a, int b) {
  (void)a; (void)b;
  button = buttonTransport = PLR_PLAY; barFocus = 0; skipFocus = 0;
  togglePlaying(); wake();
}
static void pointerButton(int i, int b) {
  (void)b;
  previewUntil=0;
  if (i < 0 || i >= PLR_NBTNS) return;
  button = i; buttonTransport = i;
  barFocus = 0; skipFocus = 0; wake();
}
static void pointerClickButton(int i, int b) {
  (void)b;
  if (i < 0 || i >= PLR_NBTNS) return;
  button = i; buttonTransport = i;
  barFocus = 0; skipFocus = 0;
  enableButton(i);
}
static void pointerBar(int a, int b) { (void)a; (void)b; barFocus = 1; skipFocus = 0; wake(); }
// Clicking the bar SEEKS there — what the mouse does in any player. A live
// channel has nowhere to go.
static void pointerFetch(int a, int b) {
  float f;
  (void)a; (void)b;
  wake();
  if (ehChannel() || durationSec <= 0.0f || barPtrW <= 0.0f) return;
  f = anim_clamp((pointer_x() - barPtrX) / barPtrW, 0.0f, 1.0f);
  posSec = f * durationSec;
  if (withVideo) playerSeek(posSec);
}
static void pointerError(int b, int unused) { (void)unused; errorButton = b; }
static void pointerErrorOk(int b, int unused) { (void)unused; errorPress(b); }
static void pointerSkip(int a, int b) { (void)a; (void)b; skipFocus = 1; barFocus = 1; wake(); }

static void drawActionsEpisode(void){
  const CatEp *next=player_next_episode();double end_pos;int kind=0;
  int span=intro_active(posSec,&end_pos,&kind);
  // THE "Next episode" BOX THAT WAS HERE WAS DELETED. It was a fixed-position
  // rectangle at {420,720} that fell over the time bar, without focus and not
  // looking clickable — the owner photographed it. The next episode is now a
  // card in the mold of episodes.c's, drawn by posplay.c, anchored above the
  // controls and with the same appearance window this box used (offerNext). Two
  // interfaces for the same thing on the same screen was the underlying defect;
  // one is left.
  (void)next;
  if (posplay_visible()) { skipFocus = 0; return; }
  if (pillNext()) { span = 1; kind = -1; }
  if(!span){skipFocus=0;return;}
  {
    // .player-skip-intro: left 64, bottom 60; with controls up it rises above
    // them (.is-raised). The slide follows `anim`, the same spring as the
    // controls, so the button doesn't jump.
    const char *rot=kind==-1?i18n("Next episode"):
                    kind==INTRO_SUMMARY?i18n("Skip recap"):
                    kind==INTRO_CREDITS?i18n("Skip credits"):
                    i18n("Skip intro");
    int sel=skipFocus&&visible;
    int ink = PLR_INK_I;
    TxtLine t=sel?txt_line(TXT_BODY,rot,ink,ink,ink,255):txt_line(TXT_BODY,rot,250,250,252,255);
    // With controls visible, anchors at 664: leaves 72 px of air to the title
    // (which starts at ~808) and the compact 72 px button doesn't invade that
    // area.
    const float h=72.0f, side=28.0f, sideIcon=36.0f, interval=16.0f;
    float w=t.w+side*2.0f+sideIcon+interval;
    float y=(NV_SCREEN_H-60.0f-h)-anim*(NV_SCREEN_H-60.0f-h-664.0f);
    // "Next episode" sits bottom-RIGHT, where the Up Next card was, so the
    // way back is found where the offer had been. Intro/recap/credits skips
    // stay at the left, as on the web.
    float px0 = kind==-1 ? NV_SCREEN_W-96.0f-w : 64.0f;
    const char *ico = kind==-1 ? "play" : "avancar";
    GfxRect p={px0,y,w,h};
    if (pointerNoPlayer()) pointer_target(p.x, p.y, p.w, p.h, pointerSkip, NULL, 0, 0);
    if(sel) surfaceFocusPlayer(p,.27f,1.0f,.96f*entry);
    else gfx_color(p,.27f,.118f,.118f,.118f,.85f*entry);
    { float inkIcon = sel ? PLR_INK : 1.0f;
      gfx_icon((GfxRect){px0+side,y+(h-sideIcon)*0.5f,sideIcon,sideIcon},
                ico,inkIcon,inkIcon,inkIcon,entry); }
    // Icon and text form a single group: symmetric padding and each centered in
    // its own box avoid the look of a loose icon in the pill.
    txt_draw_alpha(t,px0+side+sideIcon+interval,
                       y+(h-t.h)*0.5f,entry);
  }
}

static void drawStatsPlayer(void) {
  if (!statsVisible) return;
  GfxRect panel = { NV_SCREEN_W - 478.0f, 42.0f, 430.0f, 236.0f };
  float x = panel.x + 26.0f, y = panel.y + 22.0f;
  char value[64];
  const VideoTrack *audio = video_audio(video_audio_current());
  gfx_color(panel, 0.10f, 0.04f, 0.045f, 0.06f, 0.90f * entry);
  TxtLine title_text = txt_line(TXT_PG_CLOCK, i18n("Playback statistics"),
                              255, 255, 255, 255);
  txt_draw_alpha(title_text, x, y, entry);
  y += title_text.h + 14.0f;
  const char *labels[4] = { i18n("Player"), i18n("Resolution"),
                             i18n("Buffer ahead"), i18n("Selected audio") };
  const char *values[4] = { i18n("Native webOS"), value, NULL,
                             audio ? audio->label2 : "" };
  snprintf(value, sizeof value, "%d × %d", video_width(), video_height());
  char buffer[40];
  snprintf(buffer, sizeof buffer, "%.1f s",
           fmax(0.0, video_buffer_end() - posSec));
  values[2] = buffer;
  for (int i = 0; i < 4; i++) {
    TxtLine l = txt_line_cut(TXT_PG_END, labels[i], 175, 178, 184, 255, 170);
    TxtLine v = txt_line_cut(TXT_PG_END, values[i], 245, 246, 250, 255, 204);
    txt_draw_alpha(l, x, y, entry);
    txt_draw_alpha(v, panel.x + panel.w - 26.0f - v.w, y, entry);
    y += 33.0f;
  }
}

// The "+0:50" / "-1:40" pill above the bar's marker while seeking (and for
// 2.8 s after). Accent-filled so it reads at three metres; it slides with the
// marker and stays inside [xMin, xMax].
static void drawDelta(float mx, float yBase, float xMin, float xMax,
                          float a, float fr, float fg, float fb, Uint32 now) {
  float left2, al, d, w, h, x, y;
  char txt[32], t[24];
  if (!deltaUntil || (Sint32)(deltaUntil - now) <= 0) return;
  d = deltaTarget;
  if (fabsf(d) < 0.5f) return;
  left2 = (float)(Sint32)(deltaUntil - now);
  al = a * anim_clamp(left2 / 300.0f, 0.0f, 1.0f);
  fmtTime(t, sizeof t, fabsf(d), 0);
  snprintf(txt, sizeof txt, "%s%s", d > 0 ? "+" : "-", t);
  { TxtLine l = txt_line(TXT_TITLE3, txt, 255, 255, 255, 255);
    float lum = 0.2126f * fr + 0.7152f * fg + 0.0722f * fb;
    w = (float)l.w + 40.0f; h = (float)l.h + 16.0f;
    x = anim_clamp(mx - w * 0.5f, xMin, xMax - w);
    y = yBase - h;
    gfx_color((GfxRect){ x - 2.0f, y - 2.0f, w + 4.0f, h + 4.0f }, 0.5f, 0, 0, 0, 0.35f * al);
    gfx_color((GfxRect){ x, y, w, h }, 0.5f, fr, fg, fb, 0.96f * al);
    if (lum > 0.6f) l = txt_line(TXT_TITLE3, txt, 20, 20, 24, 255);
    txt_draw_alpha(l, x + 20.0f, y + 8.0f, al); }
}

// The title page's (and Home's) picture, texts included, in the same place.
static const char *coverArt(const CatItem *c) {
  const char *u;
  if (!c) return NULL;
  u = detail_art(c->imdb);
  if (!u && c->backdrop[0]) u = hero_art_url_highlight(c, settings_hero_source(), settings_hero_art_different());
  return u;
}
static void drawCoverLogo(const CatItem *c, float at, Uint32 now) {
  const float x = settings_content_x();
  const char *brand;
  GLuint logo;
  brand = hero_art_logo_session(c);
  logo = brand ? tex_get_larg_any(brand, NV_ONE_LOGO_W) : 0;
  // One that arrives while the name is on the screen takes its place in a fade.
  static RevealArt revLogo;
  static char logoOfId[64];
  float aLogo;
  if (strcmp(logoOfId, c->imdb)) {
    snprintf(logoOfId, sizeof logoOfId, "%s", c->imdb);
    reveal_settled(&revLogo);
  }
  aLogo = app_snap_held() && logo ? reveal_settled(&revLogo) : reveal_art(&revLogo, logo != 0, now);
  if (logo) {
    float ap = tex_aspect(brand), h, w;
    if (ap <= 0.0f) ap = 4.0f;
    h = NV_ONE_LOGO_H; w = h * ap;
    if (w > NV_ONE_LOGO_W) { w = NV_ONE_LOGO_W; h = w / ap; }
    gfx_rect((GfxRect){ x, NV_ONE_LOGO_BASE - h, w, h }, logo, tex_brand_dark(brand) ? GFX_BRAND : GFX_TEXT,
             0, 0, 0, 0.0f, 1, 1, 1, at * aLogo);
  }
  if (aLogo < 1.0f) {
    txt_name(c->title_text, x, NV_ONE_LOGO_BASE, 1000.0f, at * (1.0f - aLogo));
  }
}
static void drawCover(const CatItem *c, float a, Uint32 now) {
  const float x = settings_content_x();
  const char *art_img = coverArt(c), *status;
  GLuint tex = art_img ? tex_get_hero(art_img) : 0;
  float at = a * a;                      // the texts go a little before the picture
  float y = NV_ONE_TEXT_Y, fr, fg, fb;
  int ir, ig, ib;
  (void)now;
  if (a <= 0.003f || !c) return;
  // A picture that was still on its way comes up out of the black.
  { static RevealArt revArt;
    static char artOf[512];
    float aArt;
    if (strcmp(artOf, art_img ? art_img : "")) {
      snprintf(artOf, sizeof artOf, "%s", art_img ? art_img : "");
      reveal_settled(&revArt);
    }
    aArt = app_snap_held() && tex ? reveal_settled(&revArt) : reveal_art(&revArt, tex != 0, now);
    if (aArt < 1.0f) gfx_color((GfxRect){ 0, 0, NV_SCREEN_W, NV_SCREEN_H }, 0.0f, 0, 0, 0, a);
    if (tex) {
      gfx_tex_aspect_current = tex_aspect(art_img);
      gfx_drift(settings_art_drift());
      gfx_rect((GfxRect){ 0, 0, NV_SCREEN_W, NV_SCREEN_H }, tex, GFX_HERO_FULL, 0, 0, 1.0f, 0, 0, 0, 0, a * aArt);
      gfx_drift(0);
      gfx_tex_aspect_current = 0.0f;
    } }
  if (errorSource) return;               // its own texts go in the middle
  recap_draw_back(a, now);
  drawCoverLogo(c, at, now);
  status = waitText();
  recap_draw(at, waitingSource || !withVideo || !video_ready() ? status : NULL, now);
  at *= recap_cover_text();
  if (at <= 0.003f) return;
  if (lineEp[0]) {
    TxtLine l;
    settings_accent_text(&ir, &ig, &ib);
    l = txt_line_cut(TXT_COND_CALLOUT, lineEpShown(), ir, ig, ib, 255, NV_ONE_SIN_W);
    txt_draw_alpha(l, x, y, at);
    y += 46.0f;
  }
  { TxtLine l = txt_line(TXT_COND_HERO_META, status, 205, 207, 212, 255);
    // The eyes instead of a line: they look around, and are wide open when it starts.
    if (eyes_quiet()) {
      eyes_waiting(x + 89.0f, y + 56.0f, 42.0f, at, coverLine, !player_loading(), now);
      txt_draw_alpha(l, x + 206.0f, roundf(y + 56.0f - (float)l.h * 0.5f), 0.9f * at);
      return;
    }
    settings_accent(&fr, &fg, &fb);
    gfx_color((GfxRect){ x, y + 14.0f, 420.0f, 4.0f }, 0.5f, 1, 1, 1, 0.20f * at);
    if (coverLine > 0.01f)
      gfx_color((GfxRect){ x, y + 14.0f, 420.0f * coverLine, 4.0f }, 0.5f, fr, fg, fb, at);
    txt_draw_alpha(l, x, y + 34.0f, 0.9f * at); }
}

// What is behind the opening screen when there is no video yet.
static void drawBackArt(const CatItem *c) {
  GfxRect screen = { 0, 0, NV_SCREEN_W, NV_SCREEN_H };
  // A CHANNEL HAS NO BACKDROP, IT HAS A LOGO. The channels addon sends the
  // SAME image in poster/background, and it's the channel's brand — a small
  // PNG, with its own background. Stretched to 1920x1080 it becomes a giant
  // blur behind the interface, which is what the owner saw and asked to
  // remove: "leave the background black instead of the logo in the
  // background". The brand is now drawn at its own size, in the center, where
  // the name used to be in text.
  // THE SAME FULL-SCREEN POLICY as the spotlight and the detail page: the
  // background stored in the catalog is the card's, and here it takes 1920.
  const char *art_img = (c && c->backdrop[0] && !player_id_channel()[0])
                   ? hero_art_url(c) : NULL;
  GLuint tex = art_img ? tex_get_hero(art_img) : 0;   // takes the whole screen
  if (tex) {
    gfx_tex_aspect_current = tex_aspect(art_img);
    gfx_rect(screen, tex, GFX_CARD, 0, 0, 0, 0.0f, 0, 0, 0, entry);
    gfx_tex_aspect_current = 0.0f;
  } else if (player_id_channel()[0]) {
    // Real BLACK on the channel, and not the interface's near-black: with the
    // video coming in behind the page, any paint here is one more layer over
    // the hardware plane.
    gfx_color(screen, 0.0f, 0.0f, 0.0f, 0.0f, entry);
  } else {
    gfx_color(screen, 0.0f, 0.04f, 0.04f, 0.05f, entry);
  }
}

// Opening indicator: dots pulsing in the center, over the darkened art. A
// spinner would require rotation in the shader; three dots in counter-phase
// say the same thing with what already exists, and read well from afar.
static void drawLoading(const CatItem *c, Uint32 now) {
  GfxRect dark = { 0, 0, NV_SCREEN_W, NV_SCREEN_H };
  int k;
  gfx_color(dark, 0.0f, 0, 0, 0, 0.55f * entry);
  // THE CHANNEL BRAND COMES FROM THE BACKDROP WHEN THERE'S NO `logo`.
  // FrostView (and channel addons in general) doesn't fill `logo`: it sends
  // the brand in poster and background. Without this line it fell back to the
  // name in text — which is exactly the text the owner asked to replace with
  // the brand.
  const char *brand = c ? hero_art_logo_session(c) : NULL;
  if (!brand && c && player_id_channel()[0] && c->backdrop[0]) brand = c->backdrop;
  // Home/detail already normalize TMDB logos; the player was the only
  // consumer that used raw c->logo and created a second key for the same art.
  GLuint logo = brand ? tex_get_larg_any(brand, 520) : 0;
  if (logo) {
    float ar = tex_aspect(brand), w = 520, h = ar > 0 ? w / ar : 120;
    if (h > 160) { h = 160; w = h * ar; }
    gfx_rect((GfxRect){(NV_SCREEN_W-w)*.5f,NV_SCREEN_H*.5f-h-60,w,h},logo,
             tex_brand_dark(brand)?GFX_BRAND:GFX_TEXT,0,0,0,0,.95f,.95f,.97f,entry);
  } else {
    TxtLine t = txt_line_cut(TXT_COND_TITLE2,c?c->title_text:"Playing",240,241,244,255,680);
    txt_draw_alpha(t,(NV_SCREEN_W-t.w)*.5f,NV_SCREEN_H*.5f-150,entry);
  }
  // Ring with a glowing tail, animated without new textures per frame.
  { float fr, fg, fb;
    colorFocusPlayer(&fr, &fg, &fb);
    for (k = 0; k < 12; k++) {
    float ang = k * 6.2831853f / 12.0f + now * .006f;
    float br = .18f + .82f * k / 11.0f;
    GfxRect pt = {NV_SCREEN_W*.5f + cosf(ang)*24 - 4,
                  NV_SCREEN_H*.5f + sinf(ang)*24 - 4,8,8};
    gfx_color(pt,.5f,fr,fg,fb,br*entry);
    }
  }
  { TxtLine lc = txt_line(TXT_COND_CALLOUT, waitNote[0] ? waitNote : "Opening source", 236, 237, 242, 255);
    txt_draw_alpha(lc, NV_SCREEN_W * 0.5f - lc.w * 0.5f,
                       NV_SCREEN_H * 0.5f + 50, 0.85f * entry); }
  if (lineEp[0]) {
    TxtLine le = txt_line_cut(TXT_COND_PG_END,lineEpShown(),196,198,204,255,680);
    txt_draw_alpha(le,(NV_SCREEN_W-le.w)*.5f,NV_SCREEN_H*.5f+94,entry);
  }
  // The card before an episode, the same as over the cover, with the logo in its place.
  if (c && recap_shown() > 0.0f) {
    recap_draw_back(entry, now);
    drawCoverLogo(c, entry * recap_shown(), now);
    recap_draw(entry, waitingSource || !withVideo || !video_ready() ? waitText() : NULL, now);
  }
}
// Both, for the photograph that fades out over the first frames.
static void drawLoadingShot(Uint32 now) {
  const CatItem *c = item();
  drawBackArt(c);
  drawLoading(c, now);
}

void player_draw(Uint32 now) {
  (void)now;
  if (!is_open) return;
  seekr_pump();
  const CatItem *c = item();
  // LIVE COLOR: the title PLAYING rules the color (opening, OSD, pause,
  // post-play), above everything. The key is the opening screen's art just
  // below; if it has no palette yet, the detail's stays, which is the same
  // title. A live
  // channel doesn't ask: the channel logo isn't a title color, and zapping
  // would change the screen's color on every channel.
  if (c && c->backdrop[0] && !player_id_channel()[0]) {
    live_color_set(hero_art_url(c), LIVE_COLOR_PLAYER);
    if (c->logo[0]) live_color_set_logo(hero_art_logo_session(c), LIVE_COLOR_PLAYER);
  }

  // --- the video frame --- With a pipeline there's nothing to draw: the video
  // is on a hardware plane BEHIND this surface, and what's done here is opening
  // the hole it shows through. The hole has to come from HERE and not at the end
  // of the frame: done last it would erase the controls themselves. Everything
  // that comes after (veil, bar, texts) draws over the hole and stays visible,
  // because the blend's alpha is added — a 60% veil over the hole gives back 0.6
  // opacity, which is exactly the darkening wanted over the video.
  //
  // Without a pipeline, the frame's place gets the still key art. GFX_CARD with
  // radius 0 is the full-screen quad: the shader's crop (cover) is what stops
  // the 16:9 art from stretching when the screen isn't exactly 16:9.
  GfxRect screen = { 0, 0, NV_SCREEN_W, NV_SCREEN_H };
  // The source can become ready between the update and this frame: the opening
  // screen stays until its photograph is taken.
  int loading = player_loading() || (wasLoading && !coverOn());
  if (player_with_video() && !loading) {
#if defined(NV_MAC_VIDEO)
    gfx_color(screen, 0, 0, 0, 0, 1);
    mac_video_draw();
#else
    // The hole follows the SAME rectangle that went to the hardware plane,
    // clipped to the screen. Always punching the whole screen, as before, left
    // a black band in modes that don't fill everything ("Original" on a 2.39:1
    // delivered as 2.39:1):
    // the hole showed the nothing behind the plane instead of showing the
    // plane.
    PlrRect r = destWithIndent(aspectVisible(aspect));
    GfxRect hole;
    hole.x = r.x; hole.y = r.y; hole.w = r.w; hole.h = r.h;
    // Outside the hole it's BLACK, and not the key art: it's what the TV shows
    // beside the video plane, and painting something else there would create a
    // border that doesn't exist on the device.
    // GROWING FROM THE GUIDE PREVIEW: the hole follows the step's rectangle,
    // with a rounded corner, and outside it there's NO black — the guide stays
    // visible around until the video takes the screen.
    if (janActive) {
      GfxRect fa = { janNow.x, janNow.y, janNow.w, janNow.h };
      gfx_hole_radius(fa, (16.0f * (1.0f - janT)) / (fa.h > 1.0f ? fa.h : 1.0f));
    } else {
      if (hole.w < NV_SCREEN_W - 0.5f || hole.h < NV_SCREEN_H - 0.5f)
        gfx_color(screen, 0.0f, 0, 0, 0, 1.0f);
      if (hole.w > 0.0f && hole.h > 0.0f) gfx_hole(hole);
    }
#endif
  } else if (coverOn()) {
    // 2.0: nothing changes on the screen between OK and the first frame.
    drawCover(c, entry, now);
  } else {
    drawBackArt(c);
  }

  if (coverOn() && player_with_video() && !player_loading()) drawCoverOver(c, now);

  if (loading && !errorSource && !coverOn()) drawLoading(c, now);
  if (errorSource) {
    gfx_color(screen,0,.02f,.02f,.025f,.80f*entry);
    // Clipped to width: the reason carries the addon's name, which is the
    // person's.
#if defined(__APPLE__) && !defined(NV_MAC_VIDEO)
    // The Mac is a test environment for the interface: it has no TV AVPlay. The
    // generic source error was misleading when testing the Seekr thumbnail
    // here.
    const char *titleError="Video playback available on the TV";
    const char *hintError="To test the preview on Mac, point at the progress bar.";
#else
    const char *titleError=errorTitle, *hintError=errorHint;
    if(!errorTitle[0]) explainError(&titleError,&hintError);
    else if(!errorHint[0]) hintError="";
#endif
    TxtLine er=txt_line_cut(TXT_HEADLINE,titleError,240,241,243,255,NV_SCREEN_W-240);
    txt_draw_alpha(er,(NV_SCREEN_W-er.w)*.5f,424,entry);
    TxtLine aj=txt_line_cut(TXT_PG_END,hintError,192,194,200,255,NV_SCREEN_W-240);
    txt_draw_alpha(aj,(NV_SCREEN_W-aj.w)*.5f,488,entry);
    // Two real buttons side by side; one alone when there is nothing to try.
    if(!ehChannel()) {
      const char *label[2]={"Try next source","All sources"};
      int first=errorHasNext()?0:1, i;
      float w[2], total=0, bx;
      if(errorButton<first) errorButton=first;
      for(i=first;i<2;i++){ w[i]=button_width(label[i],NULL,1); total+=w[i]+(i>first?BUTTON_GAP:0); }
      bx=(NV_SCREEN_W-total)*.5f;
      for(i=first;i<2;i++) {
        GfxRect r={bx,572,w[i],BUTTON_H_PRIMARY};
        button_pill(r,label[i],NULL,errorBtnA[i],1,0,entry);
        if(pointer_active()) pointer_target(r.x,r.y,r.w,r.h,pointerError,pointerErrorOk,i,0);
        bx+=w[i]+BUTTON_GAP;
      }
    }
  }
  // While the source opens, only the art and the loading state are visible. The
  // OSD below may still be open from the previous source and would show a bar at
  // 0:00 and controls that make no sense before the video is ready.
  if (loading || (errorSource && !ehChannel())) return;

  // --- aspect mode change notice --------------------------------- It's drawn
  // BEFORE the cut by `a`: the aspect key works with the controls hidden, and a
  // notice that only appeared with the bar up would leave the change without
  // any confirmation in the most common case.
  static Uint32 toastFrom;               // it fades in as well
  if (toastUntil <= now) toastFrom = 0;
  if (toastUntil > now) {
    // Fades out in the last 200ms, which is the TV block's `transition: opacity
    // 200ms`. Appearing and disappearing abruptly reads as a drawing glitch.
    float left2 = (float)(toastUntil - now);
    if (!toastFrom) toastFrom = now;
    float at = (left2 < 200.0f ? left2 / 200.0f : anim_clamp((now - toastFrom) / 160.0f, 0, 1)) * entry;
    // ONE COMPACT DARK PILL near the top for every notice. Since 2026-12-06
    // (Roro: "the toasts are too big") the aspect-mode toast uses it too: it
    // was a 128 px accent pill with 56 px bold text, the web's TV CSS, which
    // shouted from across the room. The picker list is now the main way to
    // change the mode; this toast only confirms the 0-key shortcut.
    const char *text = toastText[0] ? toastText : player_aspect_label(aspect);
    if (deckOn()) deck_toast(text, at); else {
    TxtLine l = txt_line_cut(TXT_BODY, text, 238, 238, 240, 242,
                                 NV_SCREEN_W - 400.0f);
    float pw = (float)l.w + 56.0f, ph = 56.0f;
    // Raio e FRACAO do menor lado (ver gfx.h): 0.5 e a pilula completa.
    GfxRect pil = { (NV_SCREEN_W - pw) * 0.5f, 56.0f, pw, ph };
    gfx_color(pil, 0.5f, .07f, .075f, .085f, 0.90f * at);
    gfx_ring(pil, 0.5f, 1, 1, 1, 1, .12f * at);
    txt_draw_alpha(l, pil.x + (pw - l.w) * 0.5f,
                       pil.y + (ph - (float)l.h) * 0.5f, at); }
  }

  // BEFORE the cut by `a`: drawing it after the "playing clean" `return` would
  // make it a panel that only appears when there's already a bar on screen.
  //
  // The pause overlay uses the whole screen, as in Enhanced. The base argument
  // stays only to keep the module's interface.
  pause_screen_draw(now, NV_SCREEN_H - PLR_PAD_Y);

  // THE POST-PLAYBACK PANEL DRAWS HERE, and the place matters.
  //
  // It was at the END of this function, after the "playing clean" `return` just
  // below. While it didn't touch the controls, all was fine — there was a bar
  // on screen, `a` was high and the return didn't fire. When it started
  // collapsing the controls to occupy the footer alone, it started erasing
  // itself: `a` dropped to zero, the function returned before the last line and
  // the panel was never drawn. The video shrank (that lives in player_update)
  // and what was left was a black screen — the two reported symptoms, the
  // "flashes and doesn't appear" when opening via the button and the "it shrank
  // but everything went black" on the credits, were this same return.
  //
  // BASE AT THE BOTTOM MARGIN: with the video shrunk, the panel takes the space
  // that opened. Anchoring above the bar would waste the strip the shrink
  // exists to create.
  posplay_draw(now, NV_SCREEN_H - PLR_PAD_Y);

  // PARENTAL GUIDE, top left corner (.player-parental-guide).
  //
  // MOVED BEFORE THE "PLAYING CLEAN" RETURN (issue #31, "it needs me to toggle
  // the player menu to see it"). This whole block lived after the `if (a <=
  // 0.005f) return;` below — the SAME return that had already trapped the
  // post-playback panel (see its comment, just above).
  // `a` is the OSD's alpha (anim * entrance) and drops to zero as soon as the
  // controls finish disappearing, a few seconds after opening the title; the
  // guide uses its OWN clock (pgSince/entrance/exit, no `anim`) but depended on
  // the same early `return` just for being after it in the file. Without
  // touching the menu the OSD never stays up at all and the function never
  // reached this line; opening and closing the menu once was enough for `a` to
  // be high enough in one pass and the panel to finally draw. The `[pg]
  // opened`/`[pg] dropped` diagnostics (below) stayed silent because pgSince is
  // only written in here — the function never reached this line to write
  // anything.
  //
  // Here there was a rating badge with the title's GENRE beside it, which
  // doesn't exist in the web app — genre isn't a content warning, and "Drama"
  // inside an orange badge reads as a warning. The web shows up to five
  // "Category · Severity" lines from IMDb's parental guide, with a 6px vertical
  // bar in the accent color against the left.
  //
  // .player-parental-guide  left 64, top 48 .player-parental-line   6 wide,
  // radius 3, height = the list's .player-parental-list   padding-left 20, gap
  // 4 .player-parental-item   36 high label 22/600 white 85% · separator 22/400
  // white 40% · severity 22/400 white 50%
  //
  // ITS OWN TIMING, and not the OSD's alpha. This guide is an OPENING NOTICE:
  // it says what the movie contains before the scene starts to matter. Tied to
  // the OSD it reappeared every time the owner touched the remote, in the
  // middle of the movie, when the info no longer serves any purpose — "it
  // should only appear animated at the start of the movie and then not appear
  // anymore".
  //
  // Counts from startImage (the first frame with an image, not the screen
  // opening): comes in staggered line by line, stays PG_SEG_VISIVEL and leaves.
  // After that it doesn't come back in this playback.
  {
    int np = parental_n();
    // THE WINDOW STARTS WHEN THE RESPONSE ARRIVES, and not on the first frame.
    //
    // It was `tg < PG_SEC_TOTAL`, with tg counted from the first frame: seven
    // seconds. The query to api.tiffara.com has an EIGHT second timeout. On an
    // ordinary network it arrives after the window has closed, and the badges
    // never appear — no error, nothing on screen. It's the slow half of
    // rawldon's report (#31): "sometimes the badges appear correctly, but most
    // of the time they are missing". The other half was the request discarded
    // when another was in flight (see parental.c).
    //
    // The PG_LIMIT_SEC ceiling holds the original intent: this is a
    // START-of-movie notice. If the response takes longer than that, whoever is
    // watching has already passed the point where a notice makes sense, and it
    // no longer comes in.
    float tg = startImage ? (float)(now - startImage) / 1000.0f : -1.0f;
    // WHY IT OPENED, AND WHY IT CLOSED. Issue #31 in the second round: "I can
    // sometimes see the advisory line for only a fraction of a second, and then
    // it disappears". With only "[parental] -> N lines" you can't separate the
    // three causes — the guide never arrived, arrived after the window had
    // closed, or arrived, opened and something dropped it before the seven
    // seconds. One line per open and one per close, never per frame.
    if (np > 0 && tg >= 0.0f && !pgSince && tg < PG_LIMIT_SEC) {
      pgSince = now;
      printf("[pg] opened: %d badges, %.1fs after the image\n", np, tg);
      fflush(stdout);
    }
    if (np < 1 && pgSince) {
      // Dropped to zero WITH THE PANEL ON AIR. Only parental_request resets
      // nLines, and it only resets when the requested imdb changes — that is,
      // someone changed title underneath this playback.
      printf("[pg] dropped: the tab reset with the panel up (%.1fs of %.1f)\n",
             (float)(now - pgSince) / 1000.0f, PG_SEC_TOTAL);
      fflush(stdout);
    }
    if (np < 1) pgSince = 0;
    if (np > 0 && pgSince &&
        (float)(now - pgSince) / 1000.0f < PG_SEC_TOTAL) {
      tg = (float)(now - pgSince) / 1000.0f;
      float out2 = anim_clamp((PG_SEC_TOTAL - tg) / PG_SEC_OUT, 0.0f, 1.0f);
      float lin = PG_LINE_H, gap = PG_LINE_GAP;
      float alt = np * lin + (np - 1) * gap;
      float y0 = PLR_PAD_Y;
      // The bar only grows after the first line came in, otherwise it appears
      // alone pointing at nothing.
      float eB = anim_clamp((tg - 0.10f) / 0.34f, 0.0f, 1.0f);
      eB = 1.0f - (1.0f - eB) * (1.0f - eB);
      float fr, fg, fb;
      colorFocusPlayer(&fr, &fg, &fb);
      { GfxRect bar = { PLR_PAD_X, y0, PG_BAR_W, alt * eB };
        if (eB > 0.01f)
          gfx_color(bar, 0.5f * (PG_BAR_W / (alt * eB)),
                  fr, fg, fb, entry * out2); }
      float xt = PLR_PAD_X + PG_BAR_W + PG_LIST_PADX;
      for (int i = 0; i < np; i++) {
        float yl = y0 + i * (lin + gap);
        float ts = anim_clamp((tg - 0.18f - i * 0.10f) / 0.30f, 0.0f, 1.0f);
        float ee = 1.0f - (1.0f - ts) * (1.0f - ts);   // desaceleracao
        float ag = entry * out2 * ee;
        float dx = (1.0f - ee) * 18.0f;                // slides in from the left
        TxtLine lr, ls, lg;
        float cy, x;
        if (ag <= 0.004f) continue;
        lr = txt_line(TXT_PG_LABEL, parental_label(i), 255, 255, 255, 255);
        ls = txt_line(TXT_PG_GRAV, "\xc2\xb7",
                       (int)(fr * 255.0f + 0.5f),
                       (int)(fg * 255.0f + 0.5f),
                       (int)(fb * 255.0f + 0.5f), 255);
        lg = txt_line(TXT_PG_GRAV, parental_gravity(i), 255, 255, 255, 255);
        cy = yl + (lin - lr.h) * 0.5f;
        x  = xt - dx;
        txt_draw_alpha(lr, x, cy, ag * 0.85f);  x += lr.w;
        txt_draw_alpha(ls, x, yl + (lin - ls.h) * 0.5f, ag * 0.40f); x += ls.w;
        txt_draw_alpha(lg, x, yl + (lin - lg.h) * 0.5f, ag * 0.50f);
      }
    }
  }

  // The controls arrive with the video, not on top of the cover.
  float a = anim * entry * (coverOn() ? 1.0f - coverSeen() : 1.0f);
  // What ISN'T bar or time (title, meta, buttons, clock, badges, top veil)
  // follows `ac`: disappears in the bar-only seek (#128).
  float ac = a * full;
  if (pointerNoPlayer())
    pointer_target(0, 0, NV_SCREEN_W, NV_SCREEN_H, pointerWake, pointerPlayPause, 0, 0);
  if (deckOn()) {
    DeckNow n = deckNow();
    int dim = withVideo && controlsHdr();
    float calm = 1.0f - deckHush;
    deck_veil(a);
    gfx_opacity_group = calm;
    if (!dim && calm > .01f) drawSubtitleExternal();
    gfx_opacity_group = 1.0f;
    deck_draw(now, &n, a, entry * (coverOn() ? 1.0f - coverSeen() : 1.0f));
    if (dim) gfx_multiply(screen, 1.0f - (1.0f - PLR_HDR_UI) * a);
    gfx_opacity_group = calm;
    if (dim && calm > .01f) drawSubtitleExternal();
    gfx_opacity_group = 1.0f;
    return;
  }
  drawStatsPlayer();
  // The skip button sits ON TOP of the gradients and controls: drawn before
  // them, the footer's 400px veil drowned it as soon as the bar rose — it was
  // the "appears and disappears" of the report. Without controls it's the only
  // thing on screen.
  if (a <= 0.005f) {
    // The chrome can be fully collapsed while the subtitle is still movie
    // content. Drawing it before the return keeps ASS/SRT/VTT during most of
    // playback, when the bar isn't on screen.
    drawSubtitleExternal();
    drawActionsEpisode(); return;
  }   // tocando limpo

  // Two gradients, as on the web: .player-controls-gradient-top (150px, 0.7 ->
  // 0) and .player-controls-gradient-bottom (200px, 0 -> 0.8). The bottom one
  // holds the title and bar; the top one exists because badges and rating sit
  // at the top and without it would vanish over a bright scene. Both follow the
  // animation
  // of the controls: fixed, they'd leave a permanent shadow on every scene.
  GfxRect veil = { 0, NV_SCREEN_H - PLR_GRAD_LOW, NV_SCREEN_W, PLR_GRAD_LOW };
  // GFX_VEIL_LOW and not GFX_VEIL: that one also darkens the LEFT (made for
  // Home's hero) and left the top left corner of this rectangle dark with the
  // right transparent — the edge between the two read as a plate. In the
  // bar-only seek the bottom veil is lighter: holds the time without darkening
  // the bottom of the video the person is searching.
  gfx_rect(veil, 0, GFX_VEIL_LOW, 0, 0, 0, 0.0f, 0, 0, 0, 0.86f * a * (0.5f + 0.5f * full));
  { GfxRect top = { 0, 0, NV_SCREEN_W, PLR_GRAD_TOP };
    gfx_rect(top, 0, GFX_VEIL_TOP, 0, 0, 0, 0.0f, 0, 0, 0, 0.70f * ac); }

  /* Subtitles are content, while the gradient is player chrome. They need to
   * stay above it: otherwise a yellow or red ASS gets the controls' black
   * opacity and looks olive/brown in captures with the bar open. We keep this
   * call before the controls' texts so the subtitle stays below the buttons
   * when the user reveals them; when the chrome disappears, the return above
   * already drew the subtitle alone.
   *
   * HDR DIMMING (1.6.24) multiplies everything drawn so far at the end of this
   * function. With the subtitles lifted clear of the controls they are drawn
   * AFTER that pass instead, so they keep their own level (and their own
   * "dimmer subtitles" setting) rather than changing as the bar shows. */
  int hdrUi = withVideo && controlsHdr();
  if (!hdrUi) drawSubtitleExternal();

  // The whole block slides together: title, bar and icons are ONE object that
  // rises. Animating each line on its own produces a staggering the device
  // doesn't have.
  // The slide follows BOTH things: the OSD appearing/disappearing (`anim`) and
  // the SCREEN opening (`entrada`). Before only the first went in here, so
  // opening the player was a dry fade — the controls were born in the final
  // place, just transparent. With the opening also sliding, the block comes in
  // from below and the screen stops "blinking" to the final state.
  //
  // The opening curve is a deceleration (1-(1-t)^3) and not the raw spring: the
  // spring overshoots and comes back, and on a 200px-tall block that bounce
  // reads as a shake.
  float eEnt  = 1.0f - (1.0f - entry) * (1.0f - entry) * (1.0f - entry);
  float down = (1.0f - anim) * PLR_SLIDE
              + (1.0f - eEnt) * PLR_SLIDE * 1.8f;

  // Anchoring bottom to top, in the order of the web's .player-controls-bottom
  // column read backwards: the button row touches the bottom margin, the bar
  // sits 16px above it and the meta 12px above the bar. The margin is
  // --player-controls-y (48), not the app's general margin.
  float yRowTop = NV_SCREEN_H - PLR_PAD_Y - PLR_BTN_D - 30.0f + down;
  float cyButtons = yRowTop + PLR_BTN_D * 0.5f;
  float yBar   = yRowTop - PLR_GAP_ROW - PLR_TIME_H
                 - PLR_TIME_GAP - PLR_RAIL_H;

  // --- progress bar --- The bar takes the whole usable width, between the
  // player's margins. The dot at the tip indicates the playback position or the
  // focused position.
  // EDGE TO EDGE: touches both screen edges. With a margin it read as a loose
  // component in the middle of the footer; touching, it's the video's edge.
  float bx = PLR_MARGIN, bw = NV_SCREEN_W - PLR_MARGIN * 2.0f;
  // SAFETY MARGIN for the CONTENT (title, meta, buttons, clock).
  //
  // The track stays edge to edge on purpose — touching, it reads as the video's
  // edge. What can't touch is the TEXT: at x=0 it falls in the zone the TV cuts
  // by overscan, and the owner saw the title and time cut at both edges.
  // They're two different roles that were sharing the same x just because they
  // were born together.
  //
  // 96 is the same side margin as the title page (NV_DETP_X, the web's
  // --tv-safe-gutter-width), so the player stops being the only place in the
  // app with its own edge rule. Stays a local constant because player.c doesn't
  // include detail.h — and shouldn't just for one number.
  float cx = bx;
  float cw = bw;
  int aboutBar = pointerNoPlayer() && pointer_y() >= yBar-14.0f &&
                   pointer_y() <= yBar+PLR_RAIL_H_FOCUS+14.0f &&
                   pointer_x() >= bx && pointer_x() <= bx+bw;
  int trackPreview = !ehChannel() && (scrubbing || aboutBar ||
                    (!pointerNoPlayer() && (Sint32)(previewUntil-now)>0));
  if(trackPreview) {
    GfxRect r=seekr_view_rail(yBar);bx=r.x;bw=r.w;
    ac=0; // the seek takes the place of the title and transport buttons
  }

  float frac = ehChannel()
             ? fracChannel()
             : (durationSec > 0.0f ? anim_clamp(posSec / durationSec, 0.0f, 1.0f) : 0.0f);
  // With focus the track thickens from 6 to 10 and lightens from 0.30 to 0.45,
  // and grows DOWNWARD from the same baseline — rising would also move the meta
  // and title, which are anchored to it.
  // The track grows DOWNWARD from the same baseline — rising would also move
  // the title, which is anchored to it.
  float hRail = trackPreview ? 6.0f : barFocus ? PLR_RAIL_H_FOCUS : PLR_RAIL_H;
  if (!trackPreview) hRail += (PLR_RAIL_H_FOCUS + 6.0f - hRail) * seekGrows;
  GfxRect rail = { bx, yBar, bw, hRail };
  float fr, fg, fb;
  colorFocusPlayer(&fr, &fg, &fb);
  if(!trackPreview)gfx_color(rail, PLR_RAIL_R, 1, 1, 1, (barFocus ? 0.45f : 0.30f) * a);
  // The bar's clickable area is taller than the 4-8 px track: a thread that
  // size can't be hit with a hand in the air.
  barPtrX = bx; barPtrW = bw;
  if (pointerNoPlayer() && a > 0.3f)
    pointer_target(bx, yBar - 14.0f, bw, hRail + 28.0f, pointerBar, pointerFetch, 0, 0);
  float markerFrac = aboutBar && !ehChannel()
                      ? anim_clamp((pointer_x()-bx)/bw,0,1) : frac;
  GfxRect walked = { bx, yBar, bw * markerFrac, hRail };
  // The pipeline's buffer, between the played part and the end: it's what shows
  // the video is ahead of the clock. Without pipeline data the segment doesn't
  // exist — inventing "almost all loaded" would be worse than the plain bar. On
  // the web it's the SAME color as the fill at 0.35
  // (.player-progress-buffered).
  if(!trackPreview) {
  { float bufFrac = (!ehChannel() && durationSec > 0.0f) ? anim_clamp(video_buffer_end() / durationSec, 0.0f, 1.0f) : 0.0f;
    if (bufFrac > markerFrac + 0.004f) {
      GfxRect buf = { bx + bw * markerFrac, yBar, bw * (bufFrac - markerFrac), hRail };
      gfx_color(buf, PLR_RAIL_R, PLR_FILL_C, PLR_FILL_C, PLR_FILL_C, 0.35f * a);
    } }
  // Half a pixel already counts: with the test at 1.0 the start of the movie
  // drew nothing, and the bar seemed to only start moving after a while.
  if (walked.w > 0.5f)
    gfx_color(walked, PLR_RAIL_R, fr, fg, fb, a);
  // Light disc and accent center: the marker must stay distinct from the bar's
  // fill on the TV, even when both use the same live color.
  {
    float mx=bx+bw*markerFrac, my=yBar+hRail*.5f;
    float d=((barFocus || scrubbing || aboutBar) ? 36.0f : 28.0f) + 8.0f*seekGrows;
    const float border=3.0f;
    gfx_color((GfxRect){mx-d*.5f-border,my-d*.5f-border,d+2*border,d+2*border},
            .5f,0,0,0,.82f*a);
    gfx_color((GfxRect){mx-d*.5f,my-d*.5f,d,d},
            .5f,.98f,.98f,.98f,a);
    gfx_color((GfxRect){mx-5.0f,my-5.0f,10.0f,10.0f},
            .5f,fr,fg,fb,a);
  }

  }

  // Movie: name only. Series: name followed by S/E and episode title. The file
  // and provider belong to the sources sheet, not the transport.
  float yMetaBase = yBar - PLR_GAP_BAR;
  if (ehChannel()) {
    // Channel: in place of "S/E · episode" goes the schedule — what's on air
    // and what comes next, which is the part of the guide that matters while
    // playing. The same info the overlay opens with DOWN.
    char l1[300], l2[300];
    linesChannel(l1, sizeof l1, l2, sizeof l2);
    { TxtLine le = txt_line_cut(TXT_PLR_BODY, l1, 218,220,224,255, cw*.67f);
      yMetaBase -= le.h;
      txt_draw_alpha(le, cx, yMetaBase, ac);
      yMetaBase -= 6; }
    if (l2[0]) {
      TxtLine l2t = txt_line_cut(TXT_PG_END, l2, 160,162,170,255, cw*.67f);
      yMetaBase -= l2t.h;
      txt_draw_alpha(l2t, cx, yMetaBase, ac);
      yMetaBase -= 6;
    }
  } else if (lineEp[0]) {
    TxtLine le=txt_line_cut(TXT_PLR_BODY,lineEpShown(),218,220,224,255,cw*.67f);
    yMetaBase-=le.h;
    txt_draw_alpha(le,cx,yMetaBase,ac);
    yMetaBase-=6;
  }
  // 1.6: format pills between the title and the episode line / bar.
  if (!ehChannel() && !statsVisible && video_width() > 0) {
    yMetaBase -= 6.0f;
    drawBadges(cx, yMetaBase, ac);
    yMetaBase -= 42.0f + 12.0f;
  }

  // In Enhanced webOS the logo takes the title's place when it exists; the name
  // in text is the fallback during loading or for movies without key art.
  float topCluster = yMetaBase;   // top of the title/logo, for the subtitle lift
  { const char *brand = c ? hero_art_logo_session(c) : NULL;
    GLuint logo = brand ? tex_get_larg_any(brand, 480) : 0;
    if (logo) {
      float ar = tex_aspect(brand), w = 480.0f, h = ar > 0.0f ? w / ar : 96.0f;
      if (h > 96.0f) { h = 96.0f; w = h * ar; }
      topCluster = yMetaBase - h;
      gfx_rect((GfxRect){cx, yMetaBase - h, w, h}, logo,
               tex_brand_dark(brand) ? GFX_BRAND : GFX_TEXT,
               0, 0, 0, 0, .95f, .95f, .97f, ac);
    } else {
      const char *name_str = channelSession ? (itemChannel.title_text[0] ? itemChannel.title_text : "Channel")
                                     : (c && c->title_text[0]) ? c->title_text : "Playing";
      TxtLine lt = txt_line_cut(TXT_PLR_TITLE, name_str, 255, 255, 255, 255,
                                    cw - 520.0f);
      txt_draw_alpha(lt, cx, yMetaBase - (float)lt.h, ac);
      topCluster = yMetaBase - (float)lt.h;
    } }
  // HOW FAR THE SUBTITLES MUST RISE (at rest: `desce` taken out, so the
  // target does not slide with the controls' own entrance). Whole cluster:
  // above the title/logo. Bar only (seek with the controls hidden): above the
  // bar and its time bubble. Seek preview strip: above the thumbnails.
  { float topBar = yBar - down - (trackPreview ? 270.0f + 90.0f : 28.0f + 44.0f);
    float top = topBar + ((topCluster - down) - topBar) * (trackPreview ? 0.0f : full);
    float baseSub = NV_SCREEN_H * .92f - (subStyle.pos2 - 5) * 4.32f;
    float missing = baseSub - (top - 24.0f);
    subUpTarget = missing > 0.0f ? missing : 0.0f; }

  // 1.6 ROW: one line of round glass buttons under the bar, transport on the
  // left and the rest on the right. The focused one opens into a pill with
  // its name, like 1.6 ("Back 10 s", "Up next", "Sources"...).
  {
    // here: how much of its place each button has. The cast and the next episode can
    // arrive with the row on the screen: the others make room and the new one fades in.
    static float here[PLR_NBTNS];
    static Uint32 rowEm;
    int vis[PLR_NBTNS], n = controlsVisible(vis), on[PLR_NBTNS] = { 0 }, right = 0;
    float larg[PLR_NBTNS], totalDir = -PLR_BTN_GAP, msRow = (float)(now - rowEm);
    int settled = !rowEm || msRow > 400.0f || settings_animations_reduced();
    rowEm = now ? now : 1u;
    for (int j = 0; j < n; j++) on[vis[j]] = 1;
    for (int id = 0; id < PLR_NBTNS; id++) {
      int sel = button == id && !barFocus && !panelSide;
      float to = on[id] ? 1.0f : 0.0f;
      here[id] = settled ? to
               : anim_spring(here[id], to, (msRow > 33.0f ? 33.0f : msRow) / 1000.0f, NV_SPRING_FOCUS);
      if (here[id] < 0.01f && !on[id]) here[id] = 0.0f;
      if (here[id] <= 0.0f) continue;
      float wp = widthPill(labelButton(id));
      // Pause becomes Play while it is open: the pill grows or shrinks to the new word.
      { static float wide[PLR_NBTNS]; static Uint32 at[PLR_NBTNS];
        float ms = (float)(now - at[id]);
        wide[id] = ms > 400.0f || btnFocus[id].f < 0.05f ? wp
                 : anim_spring(wide[id], wp, (ms > 33.0f ? 33.0f : ms) / 1000.0f, NV_SPRING_FOCUS);
        at[id] = now;
        larg[id] = PLR_BTN_D + (wide[id] - PLR_BTN_D) * reveal_focus(&btnFocus[id], sel, now); }
      if (id >= PLR_GROUP_DIR) totalDir += (larg[id] + PLR_BTN_GAP) * here[id];
    }
    float px = cx, acRow = ac;
    for (int id = 0; id < PLR_NBTNS; id++) {
      if (id >= PLR_GROUP_DIR && !right) { right = 1; px = cx + cw - totalDir; }
      if (here[id] <= 0.0f) continue;
      float w = larg[id], f = btnFocus[id].f, lum = 1.0f + (PLR_INK - 1.0f) * f;
      float ac = acRow * anim_clamp(here[id] * 2.0f - 1.0f, 0.0f, 1.0f);
      float opens = w > PLR_BTN_D + 4.0f ? (w - PLR_BTN_D) / (widthPill(labelButton(id)) - PLR_BTN_D) : 0.0f;
      float mid;
      buttonPill(px, cyButtons, w, f, ac);
      if (on[id] && pointerNoPlayer() && ac > 0.3f)
        pointer_target(px, cyButtons - PLR_BTN_D * 0.5f, w, PLR_BTN_D,
                      pointerButton, pointerClickButton, id, 0);
      mid = px + PLR_BTN_D * 0.5f;
      if (id == PLR_PLAY) iconPlayPause(mid, cyButtons, ac, is_playing, lum);
      else iconFile(mid, cyButtons, ac, lum, iconButton(id), 30.0f);
      if (opens > 0.02f) {
        int ink = (int)(PLR_INK * 255.0f);
        float xt = px + PLR_BTN_D - 8.0f;
        TxtLine l = txt_line(TXT_PG_CLOCK, labelButton(id), ink, ink, ink, 255);
        gfx_crop(xt, cyButtons - PLR_BTN_D * 0.5f, px + w - xt - 18.0f, PLR_BTN_D);
        // Gone before the white is: the dark words need it behind them.
        txt_draw_alpha(l, xt, cyButtons - (float)l.h * 0.5f, ac * anim_clamp(opens * 2.0f - 1.0f, 0.0f, 1.0f));
        gfx_no_crop();
      }
      px += (w + PLR_BTN_GAP) * here[id];
    }
    // The way to the audio and subtitle sheet, under the row, as on 1.6.
    { TxtLine l = txt_line(TXT_CAPTION2, i18n("Audio and subtitles"), 236, 238, 242, 255);
      float iw = 26.0f, total = iw + 8.0f + l.w, x0 = (NV_SCREEN_W - total) * 0.5f;
      float y = cyButtons + PLR_BTN_D * 0.5f + 12.0f;
      gfx_icon((GfxRect){ x0, y + (l.h - iw) * 0.5f, iw, iw }, "plr_chevron-down",
                0.93f, 0.94f, 0.95f, ac);
      txt_draw_alpha(l, x0 + iw + 8.0f, y, ac); }
  }
  drawPanelSide(a);

  // Both times sit below the bar on webOS; the remaining one has a negative
  // sign. Live only shows the state, because there's no file duration.
  if(!trackPreview) {
    char dec[24], rest[24];
    if (ehChannel()) {
      snprintf(dec, sizeof dec, "%s", i18n("LIVE"));
      rest[0] = 0;
    } else {
      fmtTime(dec, sizeof dec, posSec, 0);
      fmtTime(rest, sizeof rest, durationSec - posSec, 1);
    }
    float ty = yBar + hRail + PLR_TIME_GAP;
    TxtLine left = txt_line(TXT_PG_CLOCK, dec, 230, 235, 241, 255);
    txt_draw_alpha(left, cx, ty, a);
    if (rest[0]) {
      TxtLine dir = txt_line(TXT_PG_CLOCK, rest, 230, 235, 241, 255);
      txt_draw_alpha(dir, cx + cw - dir.w, ty, a);
    }
  }

  if(trackPreview) {
    if(scrubbing || aboutBar) {
      previewSec=durationSec*markerFrac;
      previewUntil=now+PLR_PREVIEW_MS;
    }
    SeekrPreview frames[SEEKR_PREVIEWS];
    seekr_track(previewSec,frames);
    seekr_view_draw(frames,previewSec,durationSec,yBar,a,fr,fg,fb,seekGrows);
    { GfxRect r = seekr_view_rail(yBar);
      float f = durationSec > 0.0f ? anim_clamp(previewSec / durationSec, 0.0f, 1.0f) : 0.0f;
      drawDelta(r.x + r.w * f, yBar - 28.0f, r.x, r.x + r.w, a, fr, fg, fb, now); }
  } else if (!ehChannel()) {
    float f = durationSec > 0.0f ? anim_clamp(posSec / durationSec, 0.0f, 1.0f) : 0.0f;
    drawDelta(bx + bw * f, yBar - 28.0f, cx, cx + cw, a, fr, fg, fb, now);
  }

  // Format badges at top right. They come from the STREAM, not a constant: both
  // were fixed and announced Dolby Vision on an HDR10 file and Atmos on a
  // stereo track. A badge that lies is worse than a missing badge, because it's
  // what the owner trusts to know they got the good version.
  if (!statsVisible) {
    // CLOCK and "Ends at", which are what the web puts in this corner
    // (.player-controls-top, playerScreen.js:5846). The quality badges are the
    // port's addition and now sit BELOW them, not in their place.
    //
    // .player-clock    26/600 white 96% .player-ends-at  20/400 white 78%, just
    // below
    float yRel = PLR_PAD_Y + down;
    {
      time_t nowT = time(NULL);
      struct tm lt;
      char hour[8], end_pos[32];
      localtime_r(&nowT, &lt);
      strftime(hour, sizeof hour, "%H:%M", &lt);
      { double missing = durationSec - posSec;
        time_t t2 = nowT + (time_t)(missing > 0.0 ? missing : 0.0);
        struct tm lf; char h2[8];
        localtime_r(&t2, &lf);
        strftime(h2, sizeof h2, "%H:%M", &lf);
        // i18n ON THE FORMAT: a built sentence matches no key. It escaped the
        // first sweep of issue #12 because the "à" is written as \xc3\xa0 and
        // the literal is split in two — the search for accented words found
        // neither piece.
        snprintf(end_pos, sizeof end_pos, i18n("Termina \xc3\xa0" "s %s"), h2); }
      TxtLine lh = txt_line(TXT_PG_CLOCK, hour, 255, 255, 255, 255);
      TxtLine lf = txt_line(TXT_PG_END, end_pos, 255, 255, 255, 255);
      txt_draw_alpha(lh, NV_SCREEN_W - PLR_PAD_X - lh.w, yRel, ac * 0.96f);
      txt_draw_alpha(lf, NV_SCREEN_W - PLR_PAD_X - lf.w, yRel + lh.h + 2.0f,
                         ac * 0.78f);
      yRel += lh.h + 2.0f + lf.h;
    }

  }

  // ON TOP OF EVERYTHING: the post-playback panel is the most recent on screen.
  // Anchored at the SAME base as the pause panel, so it doesn't fall over the
  // bar.

  // THE SKIP BUTTON ALSO WITH THE CONTROLS UP. Until here it was only drawn in
  // the "playing clean" branch (a <= 0.005, above) — with the controls on
  // screen it disappeared, but KEPT THE FOCUS: any arrow inside the intro
  // raises the controls with skipFocus = 1, and the next OK skipped the intro
  // with no button in sight. Seen on the C9 on 22/09 (S1E2 of Imperfect Women:
  // the OK that should pause gave "seek to 149s", the end of the intro). The
  // position already follows `anim` (rises above the controls), only the call
  // was missing.
  if(!trackPreview)drawActionsEpisode();
  // Continuous with `a`: no step in brightness as the controls fade in/out.
  if (hdrUi) gfx_multiply(screen, 1.0f - (1.0f - PLR_HDR_UI) * a);
  if (hdrUi) drawSubtitleExternal();
}
