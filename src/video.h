// Real video playback on this TV (webOS 4.10), via direct LS2.
//
// The module draws NOTHING. The video lives on a separate HARDWARE PLANE, behind
// the app's GL surface; what the app does is open a transparent hole through
// which that plane appears (see gfx_hole). A consequence that saves hours:
// glReadPixels and the TV's capture service will NEVER photograph the video.
// That's the model, not a defect — checking playback is done by state, or by the
// access log of whoever serves the file.
//
// Why direct LS2 and not StarfishMediaAPIs, all measured on the device:
// the StarfishMediaAPIs constructor calls exit(0) when the process doesn't match
// the LS2 role's "exeName" (it isn't a crash: atexit fires and the journal stays
// silent), and even with the right role it never gets to talk to com.webos.media
// here — it answers error 202 "Media Not Found", which is an internal string of
// the lib itself. The sequence below, on the contrary, came from an ls-monitor
// capture of the TV's browser playing the same file: it's what provably works.
#ifndef NV_VIDEO_H
#define NV_VIDEO_H

// Registers on the bus and starts the event loop. 1 if it worked. Failing here
// isn't fatal: the app goes on without video.
int  video_start(void);
// THE SAME, for whoever offers itself (the detail page trailer): follows
// ls_log.h's backoff and gives up after a few refusals, instead of calling
// LSRegister every 15 s for the whole session (logs 1720-1774). Where there's
// no LS2 hub it's just video_start.
int  video_start_auto(void);
// 1 when the LS2 hub denied registration for PERMISSION
// (LS_ERROR_CODE_PERMISSION)
// this session: no video opens, and the player says so instead of "couldn't
// open the source" — the source isn't to blame.
int  video_log_denied(void);

// Starts playing. `url` is http(s):// or file://. DON'T send
// mediaTransportType:
// the transport comes from the URL prefix, and sending the field makes the load
// accept, return a mediaId and never fetch the file — silent failure.
int  video_play(const char *url);
// Same, starting at `segundos`: on LG the load holds "play" until it has
// sought, so the first frame shown is already at that second.
int  video_play_em(const char *url, double seconds);
// HELD AT THE START. With 1, asked before video_play, the next source loads and stands
// still on its first frame; with 0 it plays, or goes on loading as usual if it is not
// there yet. For the card that comes before an episode (recap.c). Whoever asks for 1
// has to ask for 0, also when the source was closed in between.
void video_hold(int hold);
// THE SAME SOURCE ON A NEW PIPELINE, from the beginning of the file, with the audio and the
// subtitle it had; `paused` = it loads and stands still. For the player, when the TV took
// the video away (another app in front needs the decoder) or the pipeline died. 0 = refused.
int  video_reload(int paused);
// 1 = whoever plays reloads what died: video_lost() turns 1 and nothing else happens. With 0
// (trailers, and a film that has not begun) video_pump reloads by itself.
void video_recover_by_app(int yes);
int  video_lost(void);
// 1 while the TV is still binding the last load to its video plane (ACB,
// ~1.5 s). The trailer waits for 0 before loading again.
int  video_bind_active(void);
// THE TV'S MUTE for the trailer (com.webos.audio setMuted): 1 mutes, 0
// unmutes at once. Starting any source (video_play) asks for 0 again; the
// trailer re-asks in the same frame. video_mute_tv_failed: the TV refused it,
// or there is no such thing here (preview).
void video_mute_tv(int m);
int  video_mute_tv_failed(void);
// Opens a YouTube video in the TV's YouTube app (LG). 0 where it can't.
int  video_open_youtube(const char *yt);
// The TV's answer when that launch failed (its errorText), else "".
const char *video_youtube_error(void);

// Call ONCE PER FRAME. Today it serves the Dolby Vision fallback deadline (see
// the comment in video.c): without this beat, a file the TV refuses with
// DolbyHdrInfo would have no image until the user gave up and left.
void video_pump(void);
void video_stop(void);
void video_pause(int paused);
// Pipeline volume, 0..100 (uMS setVolume). Exists for the muted trailer in the
// background of the title page (trailer.h); normal playback doesn't touch this.
void video_volume(int pct);
void video_fetch(double seconds);
// Playback speed (1.0 = normal). Supported on webOS through uMS setPlayRate;
// a no-op on the other targets. Resets to 1.0 when a new source starts.
void video_speed(double rate);
double video_speed_current(void);

// Rectangle of the video plane, in 1920x1080 screen coordinates. It's pinned to
// the
// screen: asking for a negative origin or a size larger than the panel DARKENS
// the plane — a hardware plane doesn't crop the excess. To enlarge, use the
// function below.
void video_window(int x, int y, int w, int h);

// THE WINDOW FOR A PLAYER OF OUR OWN (starfish.h, webOS 5 on): its name, after whatever
// played here was let go. NULL = this TV has none. Main thread, as everything about windows.
// `video_lend_place` puts a w x h picture on the whole screen, once that player has loaded;
// the next film here sets its own again.
const char *video_lend_window(void);
void        video_lend_place(int w, int h);

// Real zoom: crops the SOURCE (decoded frame coordinates, see
// video_width/video_height) and draws to the destination (screen coordinates).
// Asking for a smaller piece of the source for the same destination is what
// enlarges the image, and what takes the black bar embedded in the frame out of
// view.
void video_window_source(int sx, int sy, int sw, int sh,
                        int dx, int dy, int dw, int dh);

// 1 when the target CAN crop the source; 0 when it only knows fit and stretch.
// Whoever offers the aspect modes asks first, so as not to announce a zoom that
// won't happen.
//
// MEASURED on the QN85Q70AAGXZD (Tizen 6.0), testing the API on the TV itself:
// * setVideoRoi EXISTS but only applies to 360 video. Values outside 0..1 give
// InvalidValuesError and values INSIDE 0..1 give NotSupportedErr — the change
// of error is the proof: 0..1 passes validation and the implementation refuses.
// * setDisplayRect accepts a rectangle LARGER than the screen, but requires x
//   and y >= 0.
// "-521,-79 2966x1242" -> InvalidValuesError; "0,0,2966x1242" -> OK. Without a
// negative origin there's no way to center the crop.
// * setDisplayMethod only has LETTER_BOX, FULL_SCREEN and AUTO_ASPECT_RATIO.
// CROPPED_FULL, ORIGIN_SIZE, DST_ROI and ORIGIN_OR_LETTER: InvalidValuesError.
//
// With those three, fit and stretch work; crop and enlarge don't.
int  video_crop_source(void);
// Sends the last source/destination pair to the plane again, without dedup.
// Exists for the trailer (trailer.c): the pipeline pins the plane at more than
// one point after the load and may swallow a crop requested early.
void video_crop_reapply(void);

// URL of the current playback ("" when there's none). Exists so the tracks
// sheet can tell mkvass.c to read the ASS subtitle from inside the SAME file
// that's playing — it's the only thing that identifies the file, on both
// targets.
const char *video_url_current(void);
double video_pos(void);      // seconds; during a seek, the place it goes to
int    video_seeking(void);  // 1 from video_fetch until the film is really there
double video_duration(void);  // 0 enquanto desconhecida

// Second at which the CREDITS start, or 0 when the file doesn't say. Comes from
// the final Matroska chapter, read in the same header excerpt already
// downloaded to find the tracks' language — see mkv.h. Only applies to MKV with
// chapters; the caller needs a plan B.
double video_credits(void);
// The same, but only when a chapter says so by its name. The other one also takes the last
// chapter, which may be any scene.
double video_credits_named(void);
// 1 once this source's clock has been heard to move: a picture is coming, not just "loaded".
int    video_moves(void);
// The next source's address and headers stay out of the log: a channel's carries its login.
void   video_set_private(int yes);
// The next source is a live playlist, and the TV has to be told so: {"mediaTransportType":"HLS"}
// beside "option" in the load, as LG's own browser does. Without it uMS takes the address and
// loads nothing, with no error (seen on the C4, 2.27.1). Call BEFORE video_play; it counts once.
void   video_set_hls(int yes);
// The quality such a playlist opens in: the best one that needs no more than this. LG's player
// starts low and climbs when nobody says (option.adaptiveStreaming.bps.start, webOS 3 and on).
// It goes down by itself when the connection can't keep up. Counts once, like the one above.
void   video_set_hls_start(int kbps);
int    video_sized(void);      // 1 once this source told its size: video_width is not a guess any more
double video_buffer_end(void); // how far the buffer covers (s); 0 if unknown
// How long (ms) the pipeline has been stopped waiting for data, from uMS's
// bufferingStart/bufferingEnd event pair; 0 when NOT buffering.
//
// Exists because filling and emptying the buffer doesn't go through `paused` or
// an error: a source that dies mid-playback leaves the app with a frozen image
// and video_failed() at 0 forever. Whoever watches a channel source (app.c)
// needs this number to know the source died without saying.
unsigned video_buffering_ms(void);
// Dolby Vision claim of the chosen SOURCE (the addon describes the file). Call
// BEFORE video_play/definir_fonte: it's what decides the hdrType the ACB
// describes to tv.display.
void video_set_dv(int dv);
// The next source is a film whose name speaks of Dolby Vision or TrueHD: a player of our
// own may take it (film_out.h, Settings > Playback). Call BEFORE video_play; it counts once.
void video_set_film(int may);
// 1 = that player knows what the film is and waits to be told where to begin and with which
// sound: video_fetch and video_choose_audio cost nothing now.
int  video_can_land(void);
int  video_own(void);            // 1 = that player plays
int  video_own_films(void);      // 1 = it is on and ready: Dolby Vision out of an MKV too, for source_rank.h
int  video_own_truehd(void);     // and the soundbar gets the TrueHD of one
// It looked at this film and left it to LG's player: why, in a few words. "" = it did not.
const char *video_own_left(void);
int  video_audio_leaves(int i);  // 1 = this sound is one only LG's player has: choosing it gives the film to that one

// HEADERS THE ADDON REQUIRES (behaviorHints.proxyHeaders), one "Name: value"
// line per header. Call BEFORE video_play, together with video_set_dv. An empty
// string clears.
//
// MEASURED ON THE C9 on 18/09, with a report's addon: the CDN answers 403
// without Referer and 200 with it — and demands it on EACH SEGMENT, not just the
// playlist, so it's no use fetching only the list with headers and handing the
// rest to the pipeline. Proven that the TV can do it:
// gst-launch-1.0 souphttpsrc location=<url> ! fakesink            -> Forbidden
// ... extra-headers="headers,Referer=(string)\"<ref>\"" ! fakesink -> downloads
void video_set_headers(const char *cabs);
// The same lines, for whoever else fetches the source (subtitle extractor).
const char *video_headers_current(void);

// Is the source MP4? Call BEFORE video_play, together with video_set_dv.
//
// Serves to NOT probe the Matroska header on a file that will never have one.
// That probe downloads the start of the file over the SAME connection that's
// streaming, and on an MP4 it's guaranteed wasted work — the log itself said
// "no track read" every time.
void video_set_mp4(int ehMp4);
int    video_playing(void);
int    video_ready(void);   // 1 after loadCompleted
int    video_active(void);    // 1 as soon as there's a mediaId — it's what opens the hole
int    video_failed(void);   // 1 after a real errorText on the current source
int    video_error_code(void);   // last real uMS errorCode on the current source (0 = none)
int    video_audio_not_supported(void);
int    video_silent(void);   // and nothing else plays instead  // uMS errorCode 200: video goes on without sound
int    video_finished(void); // 1 after end of stream (endOfStream) of the current source

// --- tracks -----------------------------------------------------------------
// All of this comes from the uMS subscription's sourceInfo event: the addon
// reports none of it, and only the pipeline knows what's INSIDE the file.

// The list needs to fit whole to match the ordinals with Matroska. Releases
// with 43 subtitles exceeded the old ceiling of 32: no track got codec/ordinal
// and the subtitle never went from the TV to the app's style.
#define NV_TRACK_MAX 128

typedef struct {
  char label2[48];   // "Ingles · Atmos 5.1" ou "Legenda 3"
  char lang[8];    // "en"; empty when the file doesn't tag
  int  number;       // index selectTrack expects
  int  ordinalMkv;   // AVPlay's subtitleTrack ordinal; -1 if not reported
  int  numberMkv;    // Matroska TrackNumber (0 = unknown); numero < 0 = track the
                     // TV does not list (PGS), drawn by the app
  // Matroska CodecID ("S_TEXT/ASS", "S_TEXT/UTF8", "S_HDMV/PGS"), read from the
  // MKV header; empty outside MKV. The tracks sheet marks the ASS subtitle with
  // this (#92): it's the track the TV's pipeline draws badly.
  char codec[24];
  int  forced;       // the file marks it as forced: signs and foreign lines only
  int  original;     // the file marks it, or names it, as the title's own language
  // Audio: how many channels, whether the TV says Atmos of it (only once it has played),
  // whether the file calls it Atmos, and whether it is a commentary (mkv_name_aside).
  int  channels, atmos, calledAtmos, aside;
  char called[24];   // the file's name for an audio track without a language
} VideoTrack;

int  video_n_audio(void);
int  video_n_subtitle(void);
const VideoTrack *video_audio(int i);
const VideoTrack *video_subtitle(int i);
int  video_subtitle_ordinal_mkv(int i); // Tizen ordinal to match with TrackEntry
// MKV header probe (language, codec and ordinal of the subtitles): 0 = not back
// yet (pending or running), 1 = back (with or without a match), 2 = no probe
// (MP4 source, no URL). The subtitles sheet waits for 1 before deciding whether
// the ASS track goes to the app's overlay or stays with the TV (#92).
int  video_mkv_probed(void);
// Fires the probe now, without waiting for the buffer trigger. Harmless if it
// already ran.
void video_probe_mkv_now(void);
int  video_audio_current(void);
int  video_subtitle_current(void);   // -1 = desligada

void video_choose_audio(int i);
void video_choose_subtitle(int i);   // -1 desliga
// Text of the EMBEDDED subtitle in effect when the native player doesn't draw
// it (Samsung: AVPlay only delivers the text in onsubtitlechange, issue #122).
// Returns 1 and fills `dst` when there's a line on screen now; 0 on webOS (uMS
// draws) and on the Mac.
int  video_subtitle_native(char *dst, int size);

// External file subtitle (OpenSubtitles). uMS downloads and syncs by itself;
// the app only passes the URL.
void video_subtitle_external(const char *url);
// uMS identifies the format by the URI's extension. Addons usually deliver
// /file/123 without .srt; this function makes the URI recognizable without
// changing the file.
void video_normalize_url_subtitle(const char *url, char *dst, unsigned size);

// --- SUBTITLE STYLE -------------------------------------------------------
//
// PROVEN ON THE DEVICE (LG C9, webOS 4.10, 2026-09-02) with a movie playing:
// the five methods below really change the subtitle on screen. The test was
// visual and not by the return, because uMS answers `returnValue:true` TO
// ANYTHING — it accepted even values I invented for `charEdgeType`. In this API
// the return code is evidence of nothing.
//
// The subtitle is drawn by the PIPELINE, below the GL surface: it doesn't
// appear in glReadPixels, same as the video. Checking a change here requires
// looking at the screen.
//
// The values are the indices of the options offered in the sheet, not uMS's:
// the translation to the device's vocabulary lives in video.c, which is what
// knows the pipeline.
typedef struct {
  int size2;    // 50..200%, passo 10 (100 = padrao)
  int color;        // indice em VIDEO_SUB_COLORS
  int bg;      // 0 none; 1..4 = dark 25/50/75/100%
  int pos2;    // -20..50, passo 5 (padrao 5); quantizado no uMS
  int border;      // 0 none, 2 drop shadow (legacy 1 migrates to 2)
  int delayMs;   // negativo adianta
  int opacity;  // 0..3 = texto 100/75/50/25%
  int bold_on;    // 0 Netflix Sans Regular, 1 Netflix Sans Medium
  int source2;      // TxtFamily of text subtitles (3 = Netflix Sans, the default)
} VideoSubtitleStyle;

#define VIDEO_SUB_NCORES 6
// Names uMS accepts in charColor. Exposed because the sheet draws the labels
// and needs the same order.
extern const char *const VIDEO_SUB_COLORS[VIDEO_SUB_NCORES];
extern const char *const VIDEO_SUB_COLORS_PT[VIDEO_SUB_NCORES];

// Applies now, if there's a session. The style is SAVED and reapplied on each
// load: the pipeline is born again for each video and doesn't carry the
// previous setting.
void video_subtitle_style(const VideoSubtitleStyle *e);

// Truth about the stream, so the screen's badges don't lie.
int  video_has_atmos(void);       // of the track that plays, as the TV says
int  video_left_truehd(void);     // the file has a TrueHD track, which this TV leaves out
// 1 only when the PIPELINE's hdrType says DolbyVision. The source's claim
// (video_set_dv) doesn't enter here on purpose: see the comment in video.c.
int  video_has_dolby_vision(void);
const char *video_hdr(void);   // hdrType cru: "none", "HDR10", "DolbyVision"...
// Dimensions of the decoded FRAME, from videoInfo. They give the aspect used by
// the player's zoom modes.
int  video_width(void);
int  video_height(void);
// Rate of the decoded stream when the player reported it; 0 = unknown.
double video_fps_current(void);

// --- BLACK SCREEN WITH AUDIO PLAYING
// -------------------------------------------
//
// IT CAN'T BE DETECTED, and that was MEASURED on this device, not assumed: uMS
// reports videoInfo, sourceInfo and loadCompleted normally on files left
// without an image (recorded case: videoInfo 3840x1606 hdrType=DolbyVision,
// loadCompleted in 3212 ms, black screen with audio running). There's no
// DISPLAYED FRAME signal in uMS — currentTime advances pulled by the audio. The
// attempt at an automatic deadline fallback is recorded as removed in video.c.
//
// The two automatic fallbacks that DO EXIST cover the case where the pipeline
// contradicts the source (we ask for DolbyVision and hdrType comes back HDR10
// or none). The case left is the worst: the pipeline CONFIRMS DolbyVision, the
// ACB accepts, and there's no frame. Falling back automatically there would
// break the DV that really works on profile 5 and 8 MP4s — and that's why the
// way out is the person saying the screen is black, instead of the app
// guessing.
//
// video_force_sdr reloads the SAME source, at the current position, without
// claiming any HDR. The choice lasts the session: a later pipeline recovery
// doesn't bring Dolby Vision back behind your back.
//
// video_can_force_sdr says whether the target has anything to renegotiate —
// only webOS does. On Tizen HDR is decided by the firmware's AVPlay and there's
// no equivalent; the interface uses this to not offer a button that does
// nothing.
int  video_can_force_sdr(void);
void video_force_sdr(void);

void video_end(void);

// Called right before the TV is asked to load a film or trailer. opening.c uses
// it to let go of the audio device: one media at a time per app.
extern void (*video_before_load)(void);

#endif
