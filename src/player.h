// Native playback interface, following the official Nuvio.
// The video comes from video.c on the LG and from video_mac.c on the
// interactive Mac build.
#ifndef NV_PLAYER_H
#define NV_PLAYER_H

// VideoSubtitleStyle comes from here: the subtitle style is stored in the
// player preferences, but the video module is the one that defines it.
#include "video.h"
#include "catalog.h"
#include <SDL2/SDL.h>

// Opens playback of title `indexCatalog` (circular index, same as the
// catalog's). Title, logo, synopsis and art come from there.
//
// With NULL, waits for the source query; does not simulate a playback.
void player_open(int indexCatalog, const char *url);
void player_set_episode(int season, int episode2);
void player_of_start(void);
void player_episode_current(int *season, int *episode2);
int player_index(void);
const char *player_line_episode(void);
int player_asked_sources(void);
// The source picked from its card in the player (deck.c), -1 = none. Consumed on read.
int player_chose_source(void);
// OK on the error card: try the next source (1.6.22). Consumed on read.
int player_asked_next_source(void);
int player_asked_next(int *season, int *episode2);
const CatEp *player_next_episode(void);
// 1 in the last minutes of an episode that has a next one (source preload).
int player_preload_next(void);
// WHEN THE NEXT EPISODE CARD COMES UP, without the player's state, for the tests.
// `cred` is the second at which the credits start and `credEnd` where they end, 0 when
// nobody knows (or they run to the end). `before` is what Settings asks for: 0 = at the
// credits, else so many seconds before the end. 0 = not yet, 1 = by the time left, 2 =
// the credits are rolling.
//   - Without a mark, or with one that leaves more than 10% of the episode (at most five
//     minutes), the card waits for the last 30 seconds.
//   - A scene after the credits is still the episode: the same 30 seconds.
int player_rule_card(double posSec, double durSec, double cred, double credEnd, int before);

// DOES THE EPISODE COUNT AS WATCHED ON EXIT? — issue #100.
//
// There were TWO numbers for the same event, and they disagreed: the "next episode" card
// came up at the credits or 120 s from the end, while Trakt was only told "watched" from 90%
// on, or within the last 60 s. In an episode of 18 min the card comes at 88.9%, so taking
// the next episode the app itself offered left this one unmarked.
//
// Finished = the credits have started (a mark that leaves at most 10% of it, at most five
// minutes), or without a mark the last 120 s; and always the last 60 s. THE CARD NEVER
// COMES BEFORE THIS (player_rule_card), so whoever takes the next episode has seen this one.
int player_rule_finished(double posSec, double durSec, double cred);
void player_error_source(void);
// The same card, with the cause in place of the generic phrases (issue #112):
// `titulo` replaces "Nao foi possivel abrir a fonte" and `dica` the line
// below. Both already translated; "" or NULL keeps the generic phrase.
void player_error_source_reason(const char *title_text, const char *hint);
// 1 when what plays can't be the title: far too short for it (source_filter.h), or an
// add-on's notice. `sec` = how long it is; `forGood` = 1 a fake; `notice` = which one, when
// it is known (source_notice.h).
int  player_wrong_length(double *sec, int *forGood, int *notice);
// 1 when a video plays that is long enough to be one, and none of the above.
int  player_length_right(void);
// What the opening screen says until a video plays (translated), "" = the usual.
void player_wait_note(const char *text);
// Stops it: the player waits for the next source, and says `why` meanwhile (translated).
void player_drop_source(const char *why);
// The film has been without any sound for a moment, and the TV says why. Once per source.
int player_silent(void);
// STALL_* of stall_watch.h, once each per source, and the file's average weight.
int player_keeps_up(int *kbps);
// Short notice at the top of the player screen (the same pill as the aspect
// mode), for `ms`. Disappears on its own; the new player session clears
// whatever is up.
void player_toast(const char *text, unsigned ms);
void player_clear_error_source(void);   // "dead" source that went back to delivering
// 1 when the current source failed. The app uses it in the channel watchdog:
// a live TV stream that doesn't open switches by itself to the next in the
// list.
int  player_source_failed(void);
int  player_has_video(void);   // this session opened a video (not the trailer)

// THE APP LEFT THE SCREEN AND CAME BACK (main.c, from the window's events). Away saves the
// place everywhere Back would, pauses, and remembers whether it was playing; back goes on
// from there, loading the source again when the TV may have taken it. A key means the app
// is in front whatever the window said: it calls player_back too. Both can be repeated.
void player_away(void);
void player_back(void);
void player_glance(void);     // only the focus went: the place is saved, the film goes on
int  player_is_away(void);
// A film whose source died in the middle goes back to the same place on the same source.
// 1 = loading again, 0 = nothing to do, -1 = it died again right after: try another one.
int  player_rescue(void);

// 1 when there is a real video behind this session. The drawing uses this so
// as not to paint the key art over the video plane.
int  player_with_video(void);
int  player_subtitles_pending(void);   // the add-ons will be asked again, with the file's hash
int  player_asked_tracks(void);
// The queued title picked in the player's Up next panel (IMDb id), once.
int  player_asked_queue(char *imdb, size_t n);   // CIMA no player abre audio/legendas

// 1 while the source opens. The screen shows the key art and an indicator;
// without this the user presses Play and stares at a frozen screen without
// knowing whether it worked.
int  player_loading(void);
// 1 while a source that is ready stands still behind the "Where were we?" card (recap.h).
int   player_held(void);
// Exposed for D-pad regression: DOWN on the row must close the bar.
int  player_controls_visible(void);
int  player_panel_is_open(void);     // Cast, Filmography, Up next, Playback or Aspect ratio
void player_hide_controls(void);
// Same, for #121: focus on the time bar and the position it shows.
int   player_focus_in_bar(void);
// #128: 1 on a seek that started with the controls hidden, when only the bar
// and the time are on screen.
int   player_so_bar(void);
// #122: text of the embedded subtitle delivered by the native player, already
// cleaned.
void  player_clear_subtitle_native(char *s);
int   player_text_subtitle_native(char *dst, int size);
float player_pos_sec(void);
// The controls are the ones in the film's own colors (deck.h): the pause screen and the
// card of the next episode match them.
int player_light(void);
// Same interpolated clock used to draw the subtitles in this frame.
double player_pos_subtitle_sec(void);

// Attaches the source to an already open session. It exists because the link
// can only be requested at the last moment (see stream_age_ms), so the
// screen opens before there is a URL and the video comes in when it arrives.
void player_set_source(const char *url);

int  player_is_open(void);   // 1 while the screen exists, including during the exit fade
// Requests that only exist with a CHANNEL on air (type "channel"/"tv"):
// `player_asked_guide` — DOWN or the blue key asked for the guide overlay.
// `player_asked_zap` — the remote's CH+/CH- (NV_SCANCODE_CH_UP/DOWN): +1/-1.
int  player_asked_guide(void);
int  player_asked_zap(void);
// Channel identity frozen at opening: the catalog index can be remapped by a
// republication of the discovery in the middle of playback, and the guide's
// zap/focus can't depend on it. "" when the session isn't a channel's.
const char *player_id_channel(void);
// Marks the session as a CHANNEL with the whole item of whoever opened it —
// used by the guide, which is the one that knows what it asked to play.
void player_mark_channel(const CatItem *item);
void player_event(const SDL_Event *e);
void player_update(float dt, Uint32 now);
void player_draw(Uint32 now);
int  player_wants_quit(void);  // 1 as soon as Back was pressed
void player_end(void);

// --- CHANNEL MINI-PLAYER (PiP) ----------------------------------------------
// Leaving a channel for the home doesn't kill the broadcast: the video
// plane's destination shrinks to a corner and the app punches the surface
// there. The decode doesn't change — only where the frame goes.
//
// `player_minimizable`: 1 when the session is a channel's with a pipeline on
//   air — the app calls player_minimize() in place of player_end() on exit.
// `player_restore`:  goes back to full screen instantly (the stream never
//   stopped). `player_close_mini`: closes for good. `player_keep_mini`: marks
//   the next opening as a zap inside the PiP (CH+/- calls it before
//   playChannel) — without it, opening a channel goes back to full screen.
int  player_minimizable(void);
void player_minimize(void);
// 2.0: a film or an episode playing (not paused, not over its credits) with the
// corner turned on in Settings. player_minimize shrinks it right away, without
// waiting for the player to fade.
int  player_film_minimizable(void);
// Back on the corner: it fades out first. 0 = nothing to fade, close it now.
int  player_mini_fade_out(void);
int  player_mini_faded(void);         // 1 when it is gone from the screen
// Another episode was picked: the film goes down to black before it is changed.
int  player_go_dark(float dt);        // 1 when it is dark, or there was no film
int  player_went_dark(void);
int  player_mini_film(void);           // 1 with a film or an episode in the corner
int  player_mini_ended(void);          // it ended, failed or the sleep timer won: close it (consumed)
int  player_mini_is(const char *imdb, int season, int episode2);
void player_mini_toggle(void);         // pause / play
void player_mini_place(int top);       // 1 = top right (one-row pages), 0 = bottom right
void player_mini_cover(int yes);       // a sheet is over it: the video goes on unseen
void player_mini_focus(int yes);       // the top bar points at it
int  player_mini_active(void);
void player_keep_mini(void);
void player_restore(void);
void player_close_mini(void);
void player_mini_draw(Uint32 now);
// MINI IN THE GUIDE: the "mini" whose destination is the guide's preview (no
// frame: the guide punches and draws around it). `player_mini_no_guide` defines
// the box and turns the mode on — before player_keep_mini()+open, the new
// session is already born in the preview; with a corner PiP on air, it slides
// to the box.
// `player_minimize_to_guide`: from full screen to the preview, shrinking,
// with the same stream. `player_restore` with the mini in the guide takes the
// reverse path, growing. `player_window_animating` returns 1 and the step's
// rectangle while the window moves — the guide punches there during the shrink.
void player_mini_no_guide(float x, float y, float w, float h);
int  player_mini_no_guide_active(void);
void player_minimize_to_guide(float x, float y, float w, float h);
int  player_window_animating(float *x, float *y, float *w, float *h);

// --- ASPECT MODES -----------------------------------------------------------
// The EIGHT modes of the web app, in the same order and with the same factors
// (js/core/player/playerAspect.js). The order matters: it is what the cycle
// walks through, and changing the order here changes what the owner finds
// when pressing the key.
//
// WHY ZOOM, and not object-fit: a widescreen movie's black bar is EMBEDDED in
// the frame. A 2.39:1 delivered as 3840x2160 has a frame ratio of 1.778 — the
// same as the screen — so "fit" and "fill" give exactly the same image and
// neither cuts anything. Cutting requires ENLARGING and letting the excess
// leave the screen.
//
// The factors are 16/9 divided by the movie's ratio, not numbers chosen at
// will:  2.35:1 -> 1.32,  2.39:1 -> 1.34,  2.76:1 -> 1.55. ULTRA exists
// because CINEMA (1.34) still leaves a visible bar on a 2.76:1 — observed on
// the owner's TV, not deduced.
//
// On native the video is NOT an HTML element: it is a hardware plane behind
// the GL surface, positioned by video_window(). So each mode becomes a
// RECTANGLE, and the web's "excess leaving the viewport" becomes a rectangle
// with negative coordinates and a size larger than the screen.
typedef enum {
  PLR_ASP_ORIGINAL = 0,   // "Fit (Original)"  contain, no zoom  — DEFAULT
  PLR_ASP_CROP,           // "Crop"            cover
  PLR_ASP_STRETCH,        // "Stretch"         fill
  PLR_ASP_ZOOM_LIGHT,      // "Slight Zoom"     cover x 1.15
  PLR_ASP_ZOOM_CINEMA,    // "Cinema Zoom"     cover x 1.34
  PLR_ASP_ZOOM_ULTRA,     // "Ultra Zoom"      contain x 1.55
  PLR_ASP_FIT_HEIGHT,     // "Fit Height"      cover
  PLR_ASP_FIT_WIDTH,    // "Fit Width"       contain
  PLR_ASP_N
} PlrAspect;

// Zoom factors, equal to the web's resolveAspectScale.
#define PLR_ZOOM_LIGHT    1.15f
#define PLR_ZOOM_CINEMA  1.34f
#define PLR_ZOOM_ULTRA   1.55f
// How long the mode change notice stays on screen. 1400ms is the web's
// showAspectToast setTimeout.
#define PLR_TOAST_MS     1400u

int         player_aspect(void);              // modo atual (PlrAspect)
const char *player_aspect_label(int mode);   // "Cinema Zoom", "Encaixar"...
void        player_aspect_set(int mode);  // aplica e grava
void        player_aspect_cycle(void);       // next mode + on-screen notice

// SUBTITLE STYLE, stored in art/player.txt along with the aspect: it is a
// preference of the DEVICE and not of the title. The tracks sheet edits the
// struct and calls player_sub_style_changed(), which applies it to the pipeline
// and saves.
VideoSubtitleStyle *player_sub_style(void);
void player_sub_style_changed(void);
// A sample line in that style, centered on `cx`, at the height it has over a film.
void player_sub_preview(float cx, const char *text);
void player_sub_sync_clear(void);
double player_sub_time_file(double posSec);
// Frame-rate fix of an external subtitle (autosync): media = file * scale + delay.
// Reset to 1 with the delay. Out-of-range values become 1.
void player_sub_scale_set(double scale);
double player_sub_scale(void);
// PIECES (autosync for a subtitle made for another cut): from player time
// u = position - delay inicio[k] on, extra[k] more seconds apply. n = 0 clears.
// Survive CH +/- (they move the base delay); cleared with the delay.
#define PLAYER_SUB_MAX_PIECES 8
void player_sub_pieces_set(int n, const double *start, const double *extra);
int  player_sub_pieces(double *start, double *extra);   // returns n; arrays may be NULL
int player_sub_sync_speech(double posSec, double startSpeech);

// WHICH FIELDS THE PERSON ACTUALLY CHANGED.
//
// It exists because of ASS subtitles: the file brings its own color (the
// yellow sign, the narrator in blue) and the tracks sheet also offers color.
// When both speak, THE PERSON WINS — a setting they changed is an explicit
// intent, and overriding it with what the file thinks would be the app arguing
// with whoever is using it. While they haven't changed it, the file speaks.
//
// "Restore default" CLEARS the mark (PLR_SUB_NOTHING): going back to default is
// saying "I want the app's normal behavior", and the app's normal is to
// respect the file. Size, font and border don't enter this accounting — they
// ALWAYS beat ASS, because subtitle size on a TV is accessibility, not style.
//
// All this applies to the REDUCED parser (subtitle.c). With libass drawing,
// the file decides color, font, background, position and border (owner's
// decision on 25/09/2026, aligned with web app 1.2.0): changing the color
// erased karaoke and signs. Size remains the person's, as libass's
// proportional scale.
#define PLR_SUB_NOTHING  0
#define PLR_SUB_COLOR   1
void player_sub_style_did_play(int fields);  // PLR_SUB_NOTHING zera
int  player_sub_style_played(int field);
// DATA directory (not art) where art/player.txt is saved. Called by main.c
// with the same value as settings_dir — without this the file ended up in the
// art folder, which the TV doesn't treat as persistent. See the note in
// prefsFile (player.c).
void player_dir(const char *dir);

// What the white of controls over a video is multiplied by: less than 1 on HDR and Dolby
// Vision when Settings asks for it. The trailer player (trailer_player.c) uses it too.
float player_hdr_dim(void);
#endif
