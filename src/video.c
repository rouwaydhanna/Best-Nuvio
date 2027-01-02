#define _GNU_SOURCE 1          // strcasestr
#include "live_relay.h"
#include "video.h"
// The pipeline's last real errorCode for the current source (0 = none), for
// the player's plain-language error card (1.6.22).
static int errorCode;
int video_error_code(void) { return errorCode; }
void (*video_before_load)(void);   // see video.h
#include "media_clock.h"
#include <time.h>
#include "lang.h"
#include "langs.h"
#include "app_id.h"
#include <SDL2/SDL.h>
#include "milestone.h"
#include "mkv.h"
#include "audio_kind.h"
#include "js.h"
#include "ls_log.h"
#include "film_out.h"
#include "settings.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <pthread.h>
#include <time.h>
#include <ctype.h>
#include <stdint.h>
#include <unistd.h>
#include <signal.h>
#include <sys/wait.h>

// Names uMS accepts in charColor, and the labels the sheet shows.
//
// OUTSIDE the device #if: the tracks sheet draws the labels on the Mac too,
// where the rest of the module is a stub. Leaving them on the TV side broke the
// link of the development build — which is where the interface is checked.
const char *const VIDEO_SUB_COLORS[VIDEO_SUB_NCORES] = {
  "white", "yellow", "green", "blue", "red", "black"
};
const char *const VIDEO_SUB_COLORS_PT[VIDEO_SUB_NCORES] = {
  "White", "Yellow", "Green", "Blue", "Red", "Black"
};

static int extensionSubtitle(const char *ini, const char *end_pos) {
  static const char *const ext[] = { ".srt", ".vtt", ".smi", ".ass", ".ssa", ".sub" };
  size_t i;
  for (i = 0; i < sizeof ext / sizeof *ext; i++) {
    size_t n = strlen(ext[i]);
    const char *p;
    if ((size_t)(end_pos - ini) < n) continue;
    p = end_pos - n;
    { size_t k; for (k = 0; k < n; k++)
        if (tolower((unsigned char)p[k]) != ext[i][k]) break;
      if (k == n) return 1; }
  }
  return 0;
}

void video_normalize_url_subtitle(const char *url, char *dst, unsigned size) {
  const char *q;
  size_t before, suffix, fits;
  if (!dst || !size) return;
  dst[0] = 0;
  if (!url) return;
  q = strchr(url, '?');
  if (!q) q = url + strlen(url);
  if (extensionSubtitle(url, q)) { snprintf(dst, size, "%s", url); return; }
  before = (size_t)(q - url); suffix = strlen(q);
  fits = before + 4 + suffix;
  if (fits + 1 > size) { snprintf(dst, size, "%s", url); return; }
  memcpy(dst, url, before);
  memcpy(dst + before, ".srt", 4);
  memcpy(dst + before + 4, q, suffix + 1);
}

// ============================================================================
// FROM HERE DOWN, NOTHING COMPILES ON THE TIZEN TARGET (Emscripten).
//
// The body of this file is LS2 + dlopen + libAcbAPI + libglib, and the Samsung
// TV's browser has none of those. The problem is that ALL OF IT COMPILES under
// emcc — Emscripten's dlfcn.h brings dlopen/dlsym stubs that return NULL without
// error —, so the Tizen target fell into this branch by mistake, linked, and had
// no video without a single log line saying why. The Tizen target's body lives
// in src/video_tizen.c, on the AVPlay API; it's the same pattern src/net.c
// already uses (there libcurl via dlopen became XHR).
//
// THE GUARD STARTS HERE, and not at the top of the file, on purpose:
// VIDEO_SUB_COLORS and video_normalize_url_subtitle, just above, are pure code
// that all THREE targets use — the tracks sheet draws the color labels on the
// Mac too. Pushing the guard to the top would force duplicating them in
// video_tizen.c, and two copies of a table is one copy waiting to diverge from
// the other.
// ============================================================================
#if !defined(__EMSCRIPTEN__) && !defined(__ANDROID__)

// Declared here because loadCompleted calls it long before it's defined. The
// Mac's clang accepts the implicit one; the ARM gcc refuses — and ARM is right.
static void applyStyle(void);

// Declared here because loadCompleted calls it long before it's defined. The
// Mac's clang accepts the implicit one and the ARM gcc refuses — and ARM is
// right.
static void applyStyle(void);
// Same reason: loadCompleted and `playing` resend the remembered volume
// (volTarget, see video_volume).
static void volumeSend(void);
static int volTarget = -1;


// Defined further on (next to urlCurrent, which is what the thread consumes);
// declared here because parsing sourceInfo, well above, is what fires the
// thread. Same limit as Stream.url: the pipeline gets the original URL, and
// cutting the copy would make only the MKV/ASS probe fail (even after retrying).
static char  urlCurrent[4096];
const char *video_url_current(void) { return urlCurrent; }
// Recovery from a destroyed pipeline: requested by the luna response thread and
// executed on the main thread (video_pump), because reloading from inside the
// event handler re-enters the same path that just failed.
static int    recovering;
// 1 = the player reloads by itself what died (video_recover_by_app): video_pump leaves
// `recovering` standing for it to see (video_lost).
static int    recoverByApp;
// The reload was asked for with the film paused (video_reload): the new pipeline loads and
// stands still, as with video_hold, and "play" goes out when the person asks for it.
static int    keepPaused;
// Reloads since the last time the clock moved. A source whose pipeline dies
// before its first frame dies again on every reload (Roro, 09/12, 1.6.18:
// The Dark Knight's 4K HEVC Apple trailer reloaded 25 times, black screen,
// then the title page). After two, the source counts as failed.
static int    recoverNoAdvance;
static double resumeEm;
// Position to apply as soon as the load finishes. A seek before loadCompleted
// is sent to a pipeline that doesn't exist yet and vanishes without error.
static double posToLoad;
// START AT A POSITION (video_play_em): the trailer's sound swap reloads the
// twin playlist and must come back at the same second. The load answer holds
// "play" back while startLoad is set; loadCompleted seeks first and plays
// after, so no frame from 0 ever shows ("sometimes it restarts", Roro 07/12).
static double startRequest, startLoad;
// Safety net: if loadCompleted does not come without a play (never seen, but
// unproven on every firmware), video_pump plays and seeks after 2.5 s.
static Uint32 startRetainedEm;
// HELD AT THE START (video_hold): "play" is not sent when the load answers. heldNow = a
// pipeline stands there without it. If one never says loadCompleted that way, "play" goes
// out after HOLD_WAIT_MS and loadCompleted pauses it again (heldPlayed).
#define HOLD_WAIT_MS 4000u
static int    holdAsked, heldNow, heldPlayed;
static Uint32 heldEm;
// TRACKS to restore after a pipeline drop. Without this the video came back
// with ANOTHER audio — the new pipeline always starts on track 0, and the
// owner, who had chosen theirs, saw the choice undone by itself. `-1` = nothing
// to restore.
static int   audioToLoad = -1, subToLoad = -1;
// Defined well below; used when reading sourceInfo to apply the preferred audio
// language as soon as the tracks appear.
void video_choose_audio(int i);
static char  subUrlToLoad[1024];
// URL of the EXTERNAL subtitle in use. subCurrent doesn't represent it: whoever
// picks an OpenSubtitles subtitle touches no track of the file, only points
// setSubtitleSource. Without saving the URL, recovery brought back the embedded
// subtitle from before, or none.
static char  subUrlCurrent[1024];
// Pending seek: target and when to send it. See SEEK_REST_MS.
static int    pauseRequested;   // 1 enquanto a pausa foi pedida por nos
// Sonda de MKV pedida, esperando o buffer. Ver a nota no sourceInfo.
static int    mkvPending;
// 1 when the source was announced as MP4. See video_set_mp4.
static int    sourceMp4;
static double seekTarget;
static Uint32 seekEm;
// Declared here because video_pump calls it before the definition. The Mac's
// clang accepts the implicit one; the ARM gcc refuses — and ARM is right. Third
// time in this file.
static void seekNow(double seconds);
static void *readMkv(void *arg);
static pthread_t threadMkv;
static int       threadMkvLive;
// Monotonic pipeline identity. LS2 callbacks can outlive the unload; without a
// generation, the old response can take over the next open's state and make the
// correct load be ignored.
static unsigned  session;

#if defined(__APPLE__) || defined(NV_MAC_VIDEO)
#ifdef NV_MAC_VIDEO
#include "video_mac.h"
#endif
// Without NV_MAC_VIDEO the interface tests keep the stub, without needing to
// link FFmpeg. tools/mac.sh turns on the real backend for the interactive app.
int  video_start(void) {
#ifdef NV_MAC_VIDEO
  return mac_video_start();
#else
  return 0;
#endif
}
int video_start_auto(void) {
#ifdef NV_MAC_VIDEO
  // The detail page trailer uses the TV's back plane; on the Mac the frame is
  // only drawn in the player, so don't open invisible audio on the detail page.
  // NV_TRAILERS=1 opens them all the same: the walks press keys on them.
  return getenv("NV_TRAILERS") != NULL && video_start();
#else
  return video_start();
#endif
}
int  video_log_denied(void) { return 0; }
static char headersMac[4096];
static int holdAsked;
void video_hold(int hold) {
#ifdef NV_MAC_VIDEO
  if (holdAsked && !hold) mac_video_pause(0);
#endif
  holdAsked = hold;
}
static int hlsAsk;
int video_play(const char *u) {
  int hls = hlsAsk;
  hlsAsk = 0;
  snprintf(urlCurrent, sizeof urlCurrent, "%s", u ? u : "");
#ifdef NV_MAC_VIDEO
  char way[4400];                         // through the app, when everything goes through Nord
  if (u && u[0]) { if (!live_relay_way(u, headersMac, way, sizeof way)) { mac_video_stop(); return 0; } u = way; }
  // A TV that takes a channel and never loads it, unless it is handed over the right way
  // (live_tv.c): NV_TV_TAKES=plain, app or file. For the walk "livestubborn".
  { const char *takes = getenv("NV_TV_TAKES");
    if (takes && u && (strstr(u, ".m3u8") || hls)) {
      const char *way = !strncmp(u, "file://", 7) ? "file" : !hls ? "plain" : strstr(u, "/0.m3u8") ? "app" : "hls";
      printf("[video] pretend TV: %s, takes %s\n", way, takes);
      if (strcmp(way, takes)) { mac_video_stop(); return 1; }
    } }
  mac_video_prefer_audio(lang_audio());
  if (video_before_load) video_before_load();   // as on the TV, so the walks see what it cuts off
  media_clock_sample(0, (double)SDL_GetTicks64() / 1000.0, 0);
  int ok = mac_video_play(u, headersMac);
  if (ok && holdAsked) mac_video_pause(1);
  return ok;
#else
  return 0;
#endif
}
int video_play_em(const char *u, double s) {
  int r = video_play(u);
  if (r && s > 0.5) video_fetch(s);
  return r;
}
void video_recover_by_app(int yes) { (void)yes; }
int  video_lost(void) { return 0; }
int  video_reload(int paused) {
#ifdef NV_MAC_VIDEO
  int ok;
  if (!urlCurrent[0]) return 0;
  media_clock_sample(0, (double)SDL_GetTicks64() / 1000.0, 0);
  char way[4400];
  if (!live_relay_way(urlCurrent, headersMac, way, sizeof way)) return 0;
  ok = mac_video_play(way, headersMac);
  if (ok && (paused || holdAsked)) mac_video_pause(1);
  return ok;
#else
  (void)paused;
  return 0;
#endif
}
// No second pipeline here: the trailer falls back to its playlist swap.
int  video_bind_active(void) { return 0; }
void video_mute_tv(int m) { (void)m; }
int video_open_youtube(const char *yt) { (void)yt; return 0; }
const char *video_youtube_error(void) { return ""; }
int  video_mute_tv_failed(void) { return 1; }
void video_pump(void) {
#ifdef NV_MAC_VIDEO
  mac_video_pump();
#endif
}
void video_stop(void) {
#ifdef NV_MAC_VIDEO
  mac_video_stop();
#endif
  urlCurrent[0] = 0;
}
void video_pause(int p) {
#ifdef NV_MAC_VIDEO
  mac_video_pause(p);
#else
  (void)p;
#endif
}
void video_volume(int pct) {
#ifdef NV_MAC_VIDEO
  mac_video_volume(pct);
#else
  (void)pct;
#endif
}
// THE TV'S SEEK, in the simulator. Here the film is at the new place at once; the TV
// needs a second or more and reports the old one meanwhile. NV_SEEK_LAG=ms pretends
// that, so a walk can see what the bar does in between (journey "seeklag").
#ifdef NV_MAC_VIDEO
static double lagPos;
static Uint64 lagUntil;
static double simNow(void) { return (double)SDL_GetTicks64() / 1000.0; }
static double simReport(void) { return SDL_GetTicks64() < lagUntil ? lagPos : mac_video_pos(); }
#endif
void video_fetch(double s) {
#ifdef NV_MAC_VIDEO
  const char *lag = getenv("NV_SEEK_LAG");
  lagPos = simReport();
  if (lag) lagUntil = SDL_GetTicks64() + (Uint64)atoi(lag);
  media_clock_report(lagPos, simNow(), 0);
  media_clock_seek(s, simNow());
  media_clock_seek_sent();
  mac_video_fetch(s);
#else
  (void)s;
#endif
}
// The Mac preview player has no time-stretching, so speed stays at 1x there.
void video_speed(double rate) { (void)rate; }
double video_speed_current(void) { return 1.0; }
void video_window(int x,int y,int w,int h) {
#ifdef NV_MAC_VIDEO
  mac_video_window(x,y,w,h);
#else
  (void)x;(void)y;(void)w;(void)h;
#endif
}
// A stub that was MISSING: the function only existed in the device branch, so
// the Mac build broke at link with "_video_janela_fonte, referenced from
// _aplicarAspecto". It's the mirror of the known trap — the Mac doesn't compile
// half the pipeline, and so doesn't validate `video.c`; here it demands the
// declaration the other half lacks. Every new video function needs to appear in
// BOTH branches.
void video_window_source(int sx,int sy,int sw,int sh,int dx,int dy,int dw,int dh) {
#ifdef NV_MAC_VIDEO
  mac_video_window_source(sx,sy,sw,sh,dx,dy,dw,dh);
#else
  (void)sx;(void)sy;(void)sw;(void)sh;(void)dx;(void)dy;(void)dw;(void)dh;
#endif
}
const char *video_lend_window(void) { return "preview"; }
void video_lend_place(int w, int h) { (void)w; (void)h; }
void video_crop_reapply(void) {}
double video_pos(void) {
#ifdef NV_MAC_VIDEO
  double now = simNow();
  media_clock_report(simReport(), now, 0);
  return media_clock_read(now);
#else
  return 0;
#endif
}
int video_seeking(void) { return media_clock_seeking(); }
double video_duration(void) {
#ifdef NV_MAC_VIDEO
  return mac_video_duration();
#else
  return 0;
#endif
}
// Without a pipeline there's no file to read chapters from: on the Mac
// post-playback falls to the last-minutes plan B, which is the same path as an
// MKV without chapters. Better an honest stub than an invented number.
double video_credits(void) { return 0.0; }
double video_credits_named(void) { return 0.0; }
double video_buffer_end(void) { return 0; }
int    video_moves(void) { return video_pos() > .05; }
void   video_set_private(int yes) { (void)yes; }
void   video_set_hls(int yes) { hlsAsk = yes; }
void   video_set_hls_start(int kbps) { (void)kbps; }
int    video_sized(void) { return video_ready(); }
void video_set_dv(int dv) { (void)dv; }
void video_set_film(int may) { (void)may; }
int  video_can_land(void) { return 0; }
int  video_own(void) { return getenv("NV_OWN_PLAYER") != NULL; }   // the preview's stand-in: what the app does then
const char *video_own_left(void) { return ""; }
int  video_own_films(void) { return video_own(); }
int  video_own_truehd(void) { return video_own(); }
int  video_audio_leaves(int i) { (void)i; return 0; }
int video_playing(void) {
#ifdef NV_MAC_VIDEO
  return mac_video_playing();
#else
  return 0;
#endif
}
int video_ready(void) {
#ifdef NV_MAC_VIDEO
  return mac_video_ready();
#else
  return 0;
#endif
}
int video_active(void) {
#ifdef NV_MAC_VIDEO
  return mac_video_active();
#else
  return 0;
#endif
}
int video_failed(void) {
#ifdef NV_MAC_VIDEO
  return mac_video_failed();
#else
  return 0;
#endif
}
int  video_audio_not_supported(void) { return 0; }
// A source with one of these in its link plays without sound, or stops to load for two and
// a half seconds in every ten, for the walks: NV_SIM_SILENT=text, NV_SIM_STALLS=text.
static int simAsked(const char *name) { const char *t = getenv(name); return t && t[0] && strstr(urlCurrent, t) != NULL; }
int  video_silent(void) { return video_ready() && simAsked("NV_SIM_SILENT"); }
int  video_finished(void) {
#ifdef NV_MAC_VIDEO
  return mac_video_finished();
#else
  return 0;
#endif
}
unsigned video_buffering_ms(void) {
  unsigned t = SDL_GetTicks() % 10000u;
  return video_ready() && simAsked("NV_SIM_STALLS") && t < 2500u ? t + 1 : 0;
}
int video_n_audio(void) {
#ifdef NV_MAC_VIDEO
  return mac_video_n_audio();
#else
  return 0;
#endif
}
int  video_n_subtitle(void) {
#ifdef NV_MAC_VIDEO
  return mac_video_n_subtitle();
#else
  return 0;
#endif
}
const VideoTrack *video_audio(int i) {
#ifdef NV_MAC_VIDEO
  return mac_video_audio(i);
#else
  (void)i;return NULL;
#endif
}
const VideoTrack *video_subtitle(int i) {
#ifdef NV_MAC_VIDEO
  return mac_video_subtitle(i);
#else
  (void)i; return 0;
#endif
}
int video_subtitle_ordinal_mkv(int i) {
#ifdef NV_MAC_VIDEO
  const VideoTrack *f=mac_video_subtitle(i);return f?f->ordinalMkv:-1;
#else
  (void)i;return -1;
#endif
}
int  video_mkv_probed(void) { return 2; }
void video_probe_mkv_now(void) {}
int video_audio_current(void) {
#ifdef NV_MAC_VIDEO
  return mac_video_audio_current();
#else
  return -1;
#endif
}
int  video_subtitle_current(void) {
#ifdef NV_MAC_VIDEO
  return mac_video_subtitle_current();
#else
  return -1;
#endif
}
void video_choose_audio(int i) {
#ifdef NV_MAC_VIDEO
  mac_video_choose_audio(i);
#else
  (void)i;
#endif
}
void video_choose_subtitle(int i) {
#ifdef NV_MAC_VIDEO
  mac_video_choose_subtitle(i);
#else
  (void)i;
#endif
}
int  video_subtitle_native(char *d, int t) {
#ifdef NV_MAC_VIDEO
  return mac_video_subtitle_native(d, t);
#else
  (void)t; if (d) d[0] = 0; return 0;
#endif
}
void video_subtitle_external(const char *u) { (void)u; }
void video_subtitle_style(const VideoSubtitleStyle *e) { (void)e; }
void video_set_mp4(int m) { (void)m; }
// Headers sent by the addon, passed on to FFmpeg in the interactive build.
void video_set_headers(const char *cabs) {
  snprintf(headersMac, sizeof headersMac, "%s", cabs ? cabs : "");
}
const char *video_headers_current(void) { return headersMac; }
int  video_has_atmos(void) { return 0; }
int  video_left_truehd(void)      { return 0; }
int  video_has_dolby_vision(void) { return 0; }
const char *video_hdr(void) { return "none"; }
int video_width(void) {
#ifdef NV_MAC_VIDEO
  return mac_video_width();
#else
  return 0;
#endif
}
int video_height(void) {
#ifdef NV_MAC_VIDEO
  return mac_video_height();
#else
  return 0;
#endif
}
double video_fps_current(void) { return 0; }
int  video_can_force_sdr(void) { return 0; }
// On the Mac there's no video plane: 1 so the aspect screen offers all modes
// during development, which is the same the LG does.
int  video_crop_source(void) { return 1; }
void video_force_sdr(void) {}
void video_end(void) { video_stop(); }
#else
#include <dlfcn.h>

// Playback speed asked for the current source (1.0 = normal), and what this
// pipeline has already been sent. See video_speed.
static double speed = 1.0, velSent = 1.0;
static void velPump(void);

typedef struct LSHandle LSHandle;
typedef struct LSMessage LSMessage;
typedef int (*Filter)(LSHandle *, LSMessage *, void *);
static void call(const char *method, const char *load, Filter cb);  // used by loadCompleted
static int soLog(LSHandle *h, LSMessage *m, void *u);
static void tvMuteRestore(void);
static int toMemory(LSHandle *h, LSMessage *m, void *u);
static volatile int tvMuteWants, tvMuteSent, tvMuteFailed;   // see video_mute_tv
static void tvMutePump(void);
static int filmAsked(const char *method, const char *load);
static int reloadInner(int paused);
static void nameAudio(VideoTrack *f);

// LSError, in luna-service2's form (include/public/luna-service2/
// lunaservice.h). There's no C header in the SDK, so the struct is repeated
// here — and the 256-byte slack stays, so the lib never writes past what we
// allocated.
//
// THE `message` FIELD IS A POINTER. Up to 1.4.1 the log printed ERRO+4 as text,
// that is, the POINTER'S BYTES: it was the `msg=<garbage>` of logs 1720-1774,
// and the garbage changed on each attempt because it was the address of the new
// message. And since nobody called LSErrorFree, each refusal left that message
// allocated.
typedef struct {
  int         code;
  char       *message;
  const char *file;
  int         line;
  const char *func;
  void       *padding;
  unsigned long magic;
} NvLsError;
static union { NvLsError e; char slack[256]; } ERROR_U;
#define ERROR ((void *)&ERROR_U)

static int  (*lsErrorStart)(void *);   // LSErrorInit: poe o `magic`
static void (*lsErrorFree)(void *);   // LSErrorFree: solta a `message`

// Before EACH call that receives the LSError: frees the previous one's message
// and reinitializes the struct as the lib expects (LSErrorInit), instead of a
// plain memset.
static void errorClear(void) {
  if (ERROR_U.e.message && lsErrorFree) lsErrorFree(ERROR);
  memset(&ERROR_U, 0, sizeof ERROR_U);
  if (lsErrorStart) lsErrorStart(ERROR);
}

static void logErrorLs(const char *where) {
  const char *name_str = ls_reg_name_code(ERROR_U.e.code);
  printf("[video] %s: lsError code=%d (%s) msg=%.200s\n", where, ERROR_U.e.code,
         name_str ? name_str : "?", ERROR_U.e.message ? ERROR_U.e.message : "(empty)");
  fflush(stdout);
}

// Process context, ONCE, on the first refusal. The app's LS2 role matches by
// exeName (/var/palm/ls2-dev/roles/*/space.nuvio.native.legacy.json), and in
// the refused sessions of logs 1720-1774 the "[HLunaServiceBridge::proc]" line
// from the start was missing and HOME was /tmp — a sign the app wasn't opened
// the usual way. Hypothesis, not proof: this line is what will separate "the
// role vanished" from "the process isn't who the role describes".
static void logContextLs(void) {
  char exe[256]; ssize_t n;
  const char *home = getenv("HOME"), *app = getenv("APPID");
  n = readlink("/proc/self/exe", exe, sizeof exe - 1);
  exe[n > 0 ? n : 0] = 0;
  printf("[video] registration context: uid=%d exe=%s HOME=%s APPID=%s role=%s\n",
         (int)getuid(), exe[0] ? exe : "?", home ? home : "-", app ? app : "-",
         access("/var/palm/ls2-dev/roles/pub/" NV_APP_ID ".json", F_OK) == 0
           ? "visible" : "not visible from here");
  fflush(stdout);
}

static LsRegState regState;
static int regDenied;          // PERMISSION this session
static int regWarnedGiveup;

static int         (*lsRegister)(const char *, LSHandle **, void *);
static int         (*lsUnregister)(LSHandle *, void *);
static int         (*lsAttach)(LSHandle *, void *, void *);
static int         (*lsCall)(LSHandle *, const char *, const char *, Filter, void *, unsigned long *, void *);
static const char *(*lsPayload)(LSMessage *);
static int toMemory(LSHandle *h, LSMessage *m, void *u) {
  const char *p = lsPayload(m);
  (void)h; (void)u;
  printf("[mem] memorymanager: %.300s\n", p ? p : "(null)"); fflush(stdout);
  return 1;
}
static void *(*loopNew)(void *, int);
static void  (*loopRun)(void *);
static void  (*loopStop)(void *);

// libAcbAPI is ALWAYS via dlopen. Linking creates a DT_NEEDED and, if the lib
// is missing (it vanished in webOS 5), the process dies before main and before
// the log — not a single line is left to diagnose.
static long (*acbCreate)(void);
static int  (*acbStart)(long, int, const char *, void *);
static int  (*acbSink)(long, int);
static int  (*acbMedia)(long, const char *);
static int  (*acbState)(long, int, int, long *);
static int  (*acbWindow)(long, long, long, long, long, int, long *);
// CUSTOM window: source crop + destination rectangle. It's the path with
// permission. Calling
// luna://com.webos.service.tv.display/setCustomDisplayWindow directly is
// REFUSED by the hub — "Not permitted to send to com.webos.service.tv.display"
// —, because the app registers as com.webos.media.client.nuvio and that role
// doesn't reach the display service.
// libAcbAPI does: it exposes AcbAPI_setCustomDisplayWindow and talks to
// tv.display internally, which is how the TV's own browser does it.
static int  (*acbWindowCustom)(long, long, long, long, long,
                               long, long, long, long, int, long *);
static void (*acbDestroy)(long);
// The TV's browser calls this and we didn't: without the connect the video
// plane exists, decodes and plays audio, but isn't wired to the output — black
// screen with sound, exactly the observed symptom.
static int  (*acbConnect)(long, int, long *);
// Takes JSON as a string (confirmed: the lib calls strlen on the argument
// before building a std::string). Without this call the ACB service never
// passes anything to com.webos.service.tv.display and the video plane doesn't
// turn on — the symptom is normal audio with a black screen.
static int  (*acbVideoData)(long, const char *, long *);
static int  (*acbAudioData)(long, const char *, long *);

// ONE CALLER AT A TIME INTO THE ACB. Three threads talk to the same handle: the
// draw loop (video_window*, the trailer's window and crop), the luna loop
// (window re-applied on `playing`) and the bind thread (attachPlan, ~1 s of
// steps after each load). libAcbAPI says nothing about being thread-safe, and
// the trailer reloads a pipeline on every sound swap and every grow/shrink, so
// a bind overlapping a crop became likely: the app crashed on CH+ and on Back
// from the full-screen poster trailer (Roro, 1.5.80 / 1.5.84). Recursive, so a
// callback that comes back in on the same thread cannot deadlock.
static pthread_mutex_t acbLock2;
static pthread_once_t acbLockOne = PTHREAD_ONCE_INIT;
static void acbLockStart(void) {
  pthread_mutexattr_t at;
  pthread_mutexattr_init(&at);
  pthread_mutexattr_settype(&at, PTHREAD_MUTEX_RECURSIVE);
  pthread_mutex_init(&acbLock2, &at);
  pthread_mutexattr_destroy(&at);
}
static void acbLock(void) { pthread_once(&acbLockOne, acbLockStart); pthread_mutex_lock(&acbLock2); }
static void acbRelease(void) { pthread_mutex_unlock(&acbLock2); }
static int acbMediaT(long a, const char *m) { int r; acbLock(); r = acbMedia(a, m); acbRelease(); return r; }
static int acbStateT(long a, int b, int c, long *t) { int r; acbLock(); r = acbState(a, b, c, t); acbRelease(); return r; }
static int acbWindowT(long a, long x, long y, long w, long h, int c, long *t) {
  int r; acbLock(); r = acbWindow(a, x, y, w, h, c, t); acbRelease(); return r; }
static int acbWindowCustomT(long a, long sx, long sy, long sw, long sh,
                            long dx, long dy, long dw, long dh, int c, long *t) {
  int r; acbLock(); r = acbWindowCustom(a, sx, sy, sw, sh, dx, dy, dw, dh, c, t); acbRelease(); return r; }
static int acbConnectT(long a, int k, long *t) { int r; acbLock(); r = acbConnect(a, k, t); acbRelease(); return r; }
static int acbVideoDataT(long a, const char *d, long *t) { int r; acbLock(); r = acbVideoData(a, d, t); acbRelease(); return r; }
static int acbAudioDataT(long a, const char *d, long *t) { int r; acbLock(); r = acbAudioData(a, d, t); acbRelease(); return r; }
static int acbStartT(long a, int k, const char *id, void *cb) { int r; acbLock(); r = acbStart(a, k, id, cb); acbRelease(); return r; }
static int acbSinkT(long a, int k) { int r; acbLock(); r = acbSink(a, k); acbRelease(); return r; }
static void acbDestroyT(long a) { acbLock(); acbDestroy(a); acbRelease(); }

// ---------------------------------------------------------------- webOS 5+
//
// LG removed libAcbAPI in webOS 5.0. Without it dlopen failed, video_start returned 0 and
// NO source opened — the "streams are not playing" report from someone who tested on a
// 2020 OLED (CX, webOS 5). The path there is different: the TV's own SDL exports a window
// for the video plane and uMS receives its ID in `windowId`, in place of the
// "window_id_dummy" the ACB path uses. It's the same Kodi and moonlight do on 5+.
//
// Signatures TAKEN FROM THE SDK HEADER (SDL2/SDL_webOS.h from openlgtv's buildroot), not
// from memory:
// const char *SDL_webOSCreateExportedWindow(int type); SDL_bool
// SDL_webOSSetExportedWindow(const char *id, SDL_Rect *src, SDL_Rect *dst); SDL_bool
// SDL_webOSExportedSetCropRegion(const char *id, SDL_Rect *org, SDL_Rect *src, SDL_Rect
// *dst); void        SDL_webOSDestroyExportedWindow(const char *id); type 0 =
// SDL_WEBOS_EXPORED_WINDOW_TYPE_VIDEO (the truncated spelling is the header's).
//
// Via dlsym and not a direct call: the binary is the SAME in both worlds, and on webOS 4
// these symbols don't exist. A direct reference would become a link dependency and the
// app wouldn't start anymore on the C9, trading one broken device for another.
static const char *(*sdlExpCreate)(int);
static int         (*sdlExpWindow)(const char *, SDL_Rect *, SDL_Rect *);
static int         (*sdlExpCrop)(const char *, SDL_Rect *, SDL_Rect *, SDL_Rect *);
static void        (*sdlExpDestroy)(const char *);
// ID returned by SDL. Empty = we're on the ACB path (webOS 4).
static char        expWin[64];

static LSHandle *bus;
static void     *loop;
static pthread_t thread;
static long      acb;
// Rectangle requested by the UI. Saved because the ACB only accepts the window
// after loadCompleted, which arrives long after whoever asked.
static int       janX, janY, janW = 1920, janH = 1080;
// Last source/destination pair applied by uMS's setDisplayWindow, so as not to
// repeat the same call every frame. fonX = -1 means "nothing applied".
static int       fonX = -1, fonY, fonW, fonH, dstX = -1, dstY, dstW, dstH;
// Stream characteristics, taken from the uMS subscription's videoInfo event.
// The ACB needs them to describe the video to the display pipeline.
static int       vidW = 1920, vidH = 1080, vidRate = 30;
static double    heardAt;                     // the last position the TV told, -1 = none yet
static int       moves;                       // and it was another one than before
static int       privateAsk, isPrivate;       // see video_set_private
static int       hlsAsk, isHls, hlsStartAsk, hlsStart;               // see video_set_hls
static int       vidRateReceived;
static long      vidBits;
static char      vidScan[24] = "progressive";
// Real hdrType reported by uMS for the layer that reached the decoder. This
// beats the addon's label: a file marked HDR-DV may deliver only the HDR10
// layer on this TV/profile.
static char      vidHdr[24] = "none";
static long      seiX0, seiX1, seiX2, seiY0, seiY1, seiY2;
static long      seiWhiteX, seiWhiteY, seiMinLum, seiMaxLum;
static long      seiMaxCLL, seiMaxFALL;
static int       vuiPrim = 2, vuiTrans = 2, vuiMatrix = 2;
static int       vidDV;
// audioInfo(): the track it was about, Atmos or not, and whether any sound was heard of.
static int       saidTrack = -1, saidAtmos, audioHeard;
static int       fileTrueHD;   // the file has a TrueHD track, which this TV leaves out
// State of the Dolby Vision fallback (see the block in video_play). Declared
// HERE and not next to the function because the videoInfo parser, well above,
// marks sawVideo — and in C declaration order rules.
static int       dvInLoad, dvIndented, sawVideo;
// The person asked for NO HDR this session (see video_force_sdr). Stays on
// until the
// next source: if they asked because the screen was black, an automatic
// recovery can't bring back Dolby Vision and the black screen with it.
static int       noDVForced;

// Tracks read from sourceInfo. Saved because the screen needs them every frame
// and reprocessing the JSON in the drawing would be wasteful.
static VideoTrack trackAudio[NV_TRACK_MAX], trackSub[NV_TRACK_MAX];
static int nAudio, nSub, audioCurrent, subCurrent = -1;

// DV claim of the chosen source. Set by video_set_dv BEFORE playing, because
// video_play resets vidDV when starting a new session.
static int dvRequest;

// The readable language name lives in langs.c: addons.c needed the same table
// and kept its own, with three languages.

static char      media[64];
static double    posSec, durSec;
static int       is_playing, ready, on, failed, finished;
static double mediaNow(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC,&t); return t.tv_sec+t.tv_nsec/1e9; }
// errorCode 200 "Audio Codec Not Supported": the VIDEO keeps playing and only
// the audio dies. See the handling in lerEvento.
static int       audioNotSup;

// PLAYER_TYPE_MSE. The ACB uses this to know the source is a media pipeline and
// not a tuner.
// The ACB enums have no public header and guessing is costly: with playerType
// 10 and sink 1 the device logged "playerType":"mse","vsmSinkType":"sub" — that
// is, the video went to the SECONDARY (PIP) plane and the screen stayed black.
// The numbers are adjustable via /tmp/nuvio-acb precisely to check against what
// ls-monitor shows the ACB resolved, instead of guessing again.
static int kindPlayer = 0, kindSink = 0, estLoaded = 1, estPlaying = 2;
// hdrType of setMediaVideoData. The default is "none"; to test Dolby Vision,
// write on the SECOND line of /tmp/nuvio-acb: "dolby_vision" or "hdr10".
// Claiming DV without the pipeline asking is a lie — that's why there's NO
// automatic
// detection: uMS's sourceInfo doesn't distinguish HEVC main-10 HDR10 from DV.
static char hdrKind[24] = "none";

static void readSettingsAcb(void) {
  FILE *f = fopen("/tmp/nuvio-acb", "r");
  if (!f) return;
  if (fscanf(f, "%d %d %d %d", &kindPlayer, &kindSink, &estLoaded, &estPlaying) > 0)
    printf("[video] acb settings: player=%d sink=%d loaded=%d playing=%d\n",
           kindPlayer, kindSink, estLoaded, estPlaying);
  { // rest of the first line discarded; the SECOND line, if it exists, is the hdrType.
    char line[64];
    if (fgets(line, sizeof line, f) && fgets(line, sizeof line, f)) {
      char t[24] = "";
      if (sscanf(line, "%23s", t) == 1 && t[0]) {
        snprintf(hdrKind, sizeof hdrKind, "%s", t);
        if (strstr(hdrKind, "dolby")) vidDV = 1;
        printf("[video] acb settings: hdrType=%s\n", hdrKind);
      }
    }
  }
  fclose(f);
}

#define NV_ACB_FOREGROUND 1

// Looks for the key and requires what follows to be a NUMBER.
//
// The event is {"currentTime":{"currentTime":8580,...}}: the first occurrence
// of the key is the outer object, and atof("{...") returns 0. The bar stayed
// stuck at 0:00 with the correct duration beside it — the kind of error that
// looks like "the player doesn't update" and is actually reading the wrong
// field.
static double numberOf(const char *p, const char *key2) {
  const char *q = p;
  size_t n = strlen(key2);
  while ((q = strstr(q, key2)) != NULL) {
    const char *v = q + n;
    while (*v == ' ') v++;
    if ((*v >= '0' && *v <= '9') || *v == '-' || *v == '.') return atof(v);
    q += n;
  }
  return -1.0;
}

static pthread_t threadBind;
static volatile int bindLive = 0;   // existe um bind em andamento?
// If the new load finishes during the previous session's slow bind, keeps the
// work. video_pump starts the bind as soon as the previous thread frees up.
static volatile int bindPending;
// The trailer waits for this before loading its next pipeline (trailer.c).
int video_bind_active(void) { return bindLive || bindPending; }

// Pipeline latency: load request -> loadCompleted -> first frame. These are the
// numbers that say whether the start and buffer are healthy; without them "it's
// slow" is an impression.
static struct timespec t0Request;
static int cronAsked, cronLoad, cronFrame;
static long msSinceRequest(void) {
  struct timespec a;
  clock_gettime(CLOCK_MONOTONIC, &a);
  return (a.tv_sec - t0Request.tv_sec) * 1000L + (a.tv_nsec - t0Request.tv_nsec) / 1000000L;
}
// How far the pipeline's buffer already covers (seconds), from the bufferRange
// event.
static double bufferSec;
// Moment of the bufferingStart that has NOT yet had a bufferingEnd; 0 = not
// buffering. Written on the LS2 thread and read on the drawing one: a Uint32
// that only alternates between 0 and a stamp, the same degree of carelessness
// posSec and bufferSec already have here — a wrong read costs one frame of
// decision, never an invalid state.
static Uint32 bufferingSince;

static void wait_(int ms) { struct timespec t; t.tv_sec = ms / 1000;
  t.tv_nsec = (long)(ms % 1000) * 1000000L; nanosleep(&t, NULL); }

// The ACB's video JSON, built in parts because the HDR values change with
// what's being claimed. VUI follows H.273/HEVC: 9=BT.2020, 16=PQ (SMPTE 2084) —
// the pair HDR10 and DV ask for; SDR stays at 2 (unspecified), which is what
// was always sent and plays.
// Major webOS version of this TV. It matters because the pipeline RENAMED
// fields in
// 5.0 and a wrongly named field is silently ignored — nothing fails, HDR just
// doesn't turn on. Checked in Kodi (MediaPipelineWebOS.cpp, SetHDR):
// hdrData[m_webOSVersion < 5 ? "mediaSei" : "sei"] = sei;
// hdrData[m_webOSVersion < 5 ? "mediaVui" : "vui"] = vui; /etc/starfish-release
// gives the line "Rockhopper release 4.10.2-31 (...)" — the number after
// "release" is what counts. Without the file, the absence of libAcbAPI is
// already proof of 5+, because that's where LG removed the lib.
static int webosBigger(void) {
  static int v;
  if (v) return v;
  { FILE *f = fopen("/etc/starfish-release", "r");
    if (f) {
      char line[256];
      while (fgets(line, sizeof line, f)) {
        const char *r = strstr(line, "release ");
        if (r && sscanf(r + 8, "%d", &v) == 1 && v > 0) break;
        v = 0;
      }
      fclose(f);
    } }
  if (!v) v = expWin[0] ? 5 : 4;
  return v;
}

static void buildVideoData(char *vd, size_t n, const char *ctx,
                            const char *hkind, int prim, int trans, int matrix) {
  const char *varr = strstr(vidScan, "inter") ? "VIDEO_INTERLACED"
                   : "VIDEO_PROGRESSIVE";
  const char *kSei = webosBigger() < 5 ? "mediaSei" : "sei";
  const char *kVui = webosBigger() < 5 ? "mediaVui" : "vui";
  char color[768] = "";
  if (!strcmp(hkind, "HDR10")) {
    snprintf(color, sizeof color,
      "\"%s\":{\"displayPrimariesX0\":%ld,\"displayPrimariesX1\":%ld,"
      "\"displayPrimariesX2\":%ld,\"displayPrimariesY0\":%ld,"
      "\"displayPrimariesY1\":%ld,\"displayPrimariesY2\":%ld,"
      "\"maxContentLightLevel\":%ld,\"maxDisplayMasteringLuminance\":%ld,"
      "\"maxPicAverageLightLevel\":%ld,\"minDisplayMasteringLuminance\":%ld,"
      "\"whitePointX\":%ld,\"whitePointY\":%ld},"
      "\"%s\":{\"colorPrimaries\":%d,\"matrixCoeffs\":%d,"
      "\"transferCharacteristics\":%d,\"videoFullRangeFlag\":false},",
      kSei, seiX0, seiX1, seiX2, seiY0, seiY1, seiY2, seiMaxCLL, seiMaxLum,
      seiMaxFALL, seiMinLum, seiWhiteX, seiWhiteY,
      kVui, prim, matrix, trans);
  } else if (!strcmp(hkind, "none")) {
    snprintf(color, sizeof color,
      "\"%s\":{\"displayPrimariesX0\":0,\"displayPrimariesX1\":0,"
      "\"displayPrimariesX2\":0,\"displayPrimariesY0\":0,"
      "\"displayPrimariesY1\":0,\"displayPrimariesY2\":0,"
      "\"maxContentLightLevel\":0,\"maxDisplayMasteringLuminance\":0,"
      "\"maxPicAverageLightLevel\":0,\"minDisplayMasteringLuminance\":0,"
      "\"whitePointX\":0,\"whitePointY\":0},"
      "\"%s\":{\"colorPrimaries\":2,\"matrixCoeffs\":2,"
      "\"transferCharacteristics\":2,\"videoFullRangeFlag\":false},",
      kSei, kVui);
  }
  snprintf(vd, n,
    // - "context" with the mediaId HAS to come in the JSON itself: the
    // ACB service passes the payload as it came, it doesn't insert the field.
    // Without it
    // tv.display answers ERROR_06 "Invalid argument" with
    // "context": "" — and the error doesn't say which argument.
    "{\"content\":\"movie\",\"context\":\"%s\",\"video\":{"
    "\"adaptive\":false,\"bitRate\":%ld,"
    "\"data3D\":{\"currentPattern\":\"2d\",\"originalPattern\":\"2d\","
            "\"typeLR\":\"LR\"},"
    "\"frameRate\":%d.0,\"hdrType\":\"%s\","
    "\"height\":%d,\"width\":%d,"
    "%s"
    "\"hfr\":false,"
    "\"path\":\"network\","
    "\"pixelAspectRatio\":{\"height\":1,\"width\":1},"
    "\"rotation\":\"0\",\"scanType\":\"%s\",\"specificRendering\":\"none\""
    "}}", ctx, vidBits, vidRate, hkind, vidH, vidW, color, varr);
}

static void *attachPlan(void *u) {
  (void)u;
  // The bind is PER SESSION: each loadCompleted has to rewire the plane. It was
  // the "second playback black with sound" bug — the ACB kept pointing to the
  // previous session's mediaId, which the unload killed. The media guard covers
  // a title change in the MIDDLE of the bind (unload+load in less than ~1.5s of
  // pauses):
  // continuing would describe to tv.display a mediaId that has already died.
  char my2[64];
  snprintf(my2, sizeof my2, "%s", media);
  long task = 0;
  acbMediaT(acb, my2);            wait_(200);
  if (strcmp(media, my2)) goto outside;
  acbStateT(acb, NV_ACB_FOREGROUND, estLoaded, &task); wait_(200);
  if (strcmp(media, my2)) goto outside;
  printf("[video] connect=%d\n", acbConnectT(acb, kindSink, &task)); wait_(200);
  if (strcmp(media, my2)) goto outside;
  {
    // Strings and format copied from positive controls on the SAME TV:
    // Apple TV and Nuvio web use "DolbyVision" without SEI/VUI; HDR10 uses the
    // real SEI/VUI from videoInfo. The spelling/capitalization is semantically
    // relevant. While this didn't exist, "none" always went: the C9 displayed
    // the video mapped to SDR and the TV's HDR/DV mode never turned on —
    // exactly the symptom of the 4K test.
    char hkind[24];
    int prim = 2, trans = 2, matrix = 2;
    if (strcmp(hdrKind, "none")) { snprintf(hkind, sizeof hkind, "%s", hdrKind);
                                  prim = vuiPrim; trans = vuiTrans; matrix = vuiMatrix; }
    else if (!strcasecmp(vidHdr, "DolbyVision") || vidDV) {
                                  snprintf(hkind, sizeof hkind, "DolbyVision"); }
    else if (!strcasecmp(vidHdr, "HDR10")) {
                                  snprintf(hkind, sizeof hkind, "HDR10");
                                  prim = vuiPrim; trans = vuiTrans; matrix = vuiMatrix; }
    else                           snprintf(hkind, sizeof hkind, "none");
    char vd[2048];
    buildVideoData(vd, sizeof vd, my2, hkind, prim, trans, matrix);
    { char ad[160];
      snprintf(ad, sizeof ad,
               "{\"context\":\"%s\",\"audio\":{\"immersive\":\"none\"}}", my2);
      int rvd = acbVideoDataT(acb, vd, &task);
      printf("[video] videoData=%d (hdrType=%s)\n", rvd, hkind);
      if (!strcmp(hkind, "DolbyVision") && !strcasecmp(vidHdr, "HDR10")) {
        // The ACB accepts DolbyVision and the TV lights the badge even when the
        // MKV demuxer only delivered the HDR10 layer — in that case the plane
        // has no image. The synchronous return doesn't detect this. After
        // negotiating DV, going back to the decoder's REAL format recovers
        // image + HDR10.
        wait_(700);
        buildVideoData(vd, sizeof vd, my2, "HDR10", vuiPrim, vuiTrans, vuiMatrix);
        printf("[video] MKV DV delivered as HDR10; real fallback: %d\n",
               acbVideoDataT(acb, vd, &task));
      } else if (!strcmp(hkind, "DolbyVision") && !strcasecmp(vidHdr, "none")) {
        // DV profile this TV's demuxer didn't recognize even as an HDR10 layer.
        // The badge turns on, but there's no DV frame; going back to SDR
        // guarantees an image. A recognized MP4 comes as DolbyVision and
        // doesn't get here.
        wait_(700);
        buildVideoData(vd, sizeof vd, my2, "none", 2, 2, 2);
        printf("[video] DV not recognized by the decoder; SDR fallback: %d\n",
               acbVideoDataT(acb, vd, &task));
      } else if (rvd != 1 && strcmp(hkind, "none")) {
        buildVideoData(vd, sizeof vd, my2, "none", 2, 2, 2);
        printf("[video] videoData refused hdrType=%s, retrying without HDR: %d\n",
               hkind, acbVideoDataT(acb, vd, &task));
      }
      if (acbAudioData) {
        printf("[video] audioData=%d\n", acbAudioDataT(acb, ad, &task));
      }
      fflush(stdout);
    }
    wait_(300);
    if (strcmp(media, my2)) goto outside;
  }
  // WITH A SOURCE CROP ALREADY REQUESTED, pins the plane with the crop — the
  // plain window here was what undid the trailer's zoom (trailer.c asks for the
  // crop as soon as videoInfo arrives, and this bind finishes after that).
  if (fonX >= 0 && acbWindowCustom)
    acbWindowCustomT(acb, fonX, fonY, fonW, fonH, dstX, dstY, dstW, dstH,
                    (dstX == 0 && dstY == 0 && dstW == 1920 && dstH == 1080), &task);
  else
    acbWindowT(acb, janX, janY, janW, janH,
              (janX == 0 && janY == 0 && janW == 1920 && janH == 1080), &task);
  acbStateT(acb, NV_ACB_FOREGROUND, estPlaying, &task);
  printf("[video] plane stuck at %d,%d %dx%d%s\n", janX, janY, janW, janH,
         fonX >= 0 ? " (with crop)" : "");
  fflush(stdout);
outside:
  if (strcmp(media, my2)) printf("[video] bind aborted: the media changed midway\n");
  bindLive = 0;
  return NULL;
}

// See the comment in lerEvento (#111). Only does something when there's ALREADY
// a crop applied on this media; the path is the same video_window_source would
// use.
static void cropNoFirstFrame(void) {
  if (fonX < 0 || !on || !media[0]) return;
  if (expWin[0] && sdlExpCrop) {
    SDL_Rect org, src, dst;
    int ok;
    org.x = 0; org.y = 0; org.w = vidW > 0 ? vidW : 1920; org.h = vidH > 0 ? vidH : 1080;
    src.x = fonX; src.y = fonY; src.w = fonW; src.h = fonH;
    dst.x = dstX; dst.y = dstY; dst.w = dstW; dst.h = dstH;
    ok = sdlExpCrop(expWin, &org, &src, &dst);
    printf("[video] crop reapplied on the first frame (exported window) -> %d\n", ok);
    fflush(stdout);
  } else if (acb && acbWindowCustom) {
    printf("[video] crop reapplied on the first frame (acb)\n");
    video_crop_reapply();
  }
}

// "English  ·  Atmos 5.1". The language goes through i18n here and not the whole line, which
// is in no table.
static void nameAudio(VideoTrack *f) {
  char kind[32];
  audio_kind_text(f->codec, f->channels, f->atmos, kind, sizeof kind);
  snprintf(f->label2, sizeof f->label2, "%.24s%s%.18s",
           f->lang[0] && strcmp(f->lang, "und") ? i18n(lang_name(f->lang)) : f->called[0] ? f->called : i18n("Track"),
           kind[0] ? "  \xc2\xb7  " : "", kind);
}

// WHAT THE TV SAYS OF THE TRACK THAT PLAYS, a moment after it starts:
//   {"audioInfo":{"track":20,"immersive":"ATMOS",...}}
//   {"audioInfo":{"track":0,"dualMono":false,"codec-name":"dts_hd_ma",...}}
// (Roro's C4, 2026-12-26.) sourceInfo's list says "none" of every track, and it may come
// after this. That it comes at all is also the sign that some sound is playing.
static void audioInfo(const char *p) {
  int track = (int)numberOf(p, "\"track\":");
  const char *name = strstr(p, "\"codec-name\":\"");
  audioHeard = 1;
  if (track < 0) return;
  if (strstr(p, "\"immersive\":\"")) {
    saidTrack = track;
    saidAtmos = strstr(p, "\"immersive\":\"ATMOS\"") != NULL;
    if (track < nAudio && trackAudio[track].atmos != saidAtmos) { trackAudio[track].atmos = saidAtmos; nameAudio(&trackAudio[track]); }
  }
  if (name && track < nAudio && audio_kind_same(trackAudio[track].codec, name + 14)) {
    size_t k = strcspn(name += 14, "\"");
    snprintf(trackAudio[track].codec, sizeof trackAudio[track].codec, "%.*s", (int)(k < 23 ? k : 23), name);
    nameAudio(&trackAudio[track]);
  }
}

static int heard(const char *p, unsigned mySession);
static int toEvent(LSHandle *h, LSMessage *m, void *u) {
  (void)h;
  return heard(lsPayload(m), (unsigned)(uintptr_t)u);
}
// What LG's film player says, or ours in the same words (film_out.h).
static int heard(const char *p, unsigned mySession) {
  if (mySession != session) return 1;
  if (!p) return 1;
  // The uMS payload may come with a '\n' at the end (measured on the C9 on
  // 23/09: 4370 of 4391 "[video] ev" lines followed by an empty line). Cut only
  // in the log. CLOCK EVENTS ARE SAMPLED IN THE LOG. currentTime arrives every
  // ~200 ms and bufferRange/streamingInfo/subtitlePosition almost as often: in
  // 1.4.3 field logs they were 84% of the log, and the 200 KB of the automatic
  // upload covered only ~4 minutes of movie — what happened before the problem
  // had already gone. One of each type every 30 s is enough to know the video
  // was moving; state, error, sourceInfo and the rest stay whole.
  { static Uint32 lastRel[4];
    static const char *const CLOCK[4] = {
      "\"currentTime\"", "\"bufferRange\"", "\"streamingInfo\"", "subtitlePosition"
    };
    size_t n = strlen(p);
    int k, login = 1;
    for (k = 0; k < 4; k++)
      if (strstr(p, CLOCK[k])) {
        Uint32 now = SDL_GetTicks();
        if (lastRel[k] && now - lastRel[k] < 30000) login = 0;
        else lastRel[k] = now;
        break;
      }
    if (strstr(p, "\"error") || strstr(p, "rror\"")) login = 1;   // errors always go out
    while (n && (p[n - 1] == '\n' || p[n - 1] == '\r' || p[n - 1] == ' ')) n--;
    if (login) { printf("[video] ev %.*s\n", (int)n, p); fflush(stdout); } }
  if (strstr(p, "\"audioInfo\"")) audioInfo(p);
  if (strstr(p, "sourceInfo")) {
    const char *q;
    nAudio = nSub = 0;
    // Walks audioTrackInfo item by item. sourceInfo is a single object, so
    // walking the "{" after the array's key is enough here.
    q = strstr(p, "\"audioTrackInfo\"");
    if (q) {
      const char *endVet = strchr(q, ']');
      const char *o = strchr(q, '{');
      while (o && nAudio < NV_TRACK_MAX && (!endVet || o < endVet)) {
        const char *fo = strchr(o, '}');
        VideoTrack *f = &trackAudio[nAudio];
        memset(f, 0, sizeof *f);
        f->number = nAudio;
        { const char *l = strstr(o, "\"language\":\"");
          if (l && (!fo || l < fo)) {
            size_t k = 0; l += 12;
            while (*l && *l != '"' && k + 1 < sizeof f->lang) f->lang[k++] = *l++;
            f->lang[k] = 0;
            if (!strcmp(f->lang, "(null)")) f->lang[0] = 0;
          } }
        { const char *c2 = strstr(o, "\"codec\":\"");
          if (c2 && (!fo || c2 < fo)) {
            size_t k = 0; c2 += 9;
            while (*c2 && *c2 != '"' && k + 1 < sizeof f->codec) f->codec[k++] = *c2++;
            f->codec[k] = 0;
          } }
        { const char *m = strstr(o, "\"immersive\":\"ATMOS\"");
          f->atmos = (m && (!fo || m < fo)) || (saidAtmos && saidTrack == nAudio); }
        { double c3 = numberOf(o, "\"channels\":"); f->channels = c3 > 0 ? (int)c3 : 0; }
        nameAudio(f);
        nAudio++;
        o = fo ? strchr(fo, '{') : NULL;
      }
    }
    // DIAGNOSTICS: dumps the RAW sourceInfo once per title. The TV doesn't
    // return subtitle language in the owner's files (all come out as "Subtitle
    // N"), and without seeing the real JSON any fix is a guess — it could be
    // another field name, it could be the pipeline really doesn't tag them.
    // Read with: sshpass ... scp root@TV:/tmp/nuvio-faixas.json .
    { static int dumped;
      if (!dumped) {
        FILE *fd = fopen("/tmp/nuvio-faixas.json", "w");
        if (fd) { fputs(p, fd); fclose(fd); dumped = 1; }
      } }

    q = strstr(p, "\"subtitleTrackInfo\"");
    if (q) {
      const char *endVet = strchr(q, ']');
      const char *o = strchr(q, '{');
      while (o && nSub < NV_TRACK_MAX && (!endVet || o < endVet)) {
        const char *fo = strchr(o, '}');
        VideoTrack *f = &trackSub[nSub];
        memset(f, 0, sizeof *f);
        f->number = (int)numberOf(o, "\"trackNum\":");
        // Resolved only when the MKV header arrives (readMkv). The memset above
        // would leave 0, which is a VALID ordinal — the first subtitle.
        f->ordinalMkv = -1;
        { const char *l = strstr(o, "\"language\":\"");
          if (l && (!fo || l < fo)) {
            size_t k = 0; l += 12;
            while (*l && *l != '"' && k + 1 < sizeof f->lang) f->lang[k++] = *l++;
            f->lang[k] = 0;
            if (!strcmp(f->lang, "(null)")) f->lang[0] = 0;
          } }
        // A file without a language tag is the common case in release MKVs.
        // Numbering is honest; inventing "English" would be worse.
        if (f->lang[0])
          snprintf(f->label2, sizeof f->label2, "%s", i18n(lang_name(f->lang)));
        else
          snprintf(f->label2, sizeof f->label2, i18n("Subtitle %d"), f->number + 1);
        nSub++;
        o = fo ? strchr(fo, '{') : NULL;
      }
    }
    printf("[video] tracks: audio=%d subtitle=%d\n", nAudio, nSub);
    fflush(stdout);

    // Picks the audio in the preferred language, if there is one and the file
    // has it. Without a preference, or without a matching track, DOESN'T touch
    // anything: the pipeline's choice (track 0) is better than one swapped by
    // guess — whoever wants another opens the tracks sheet, which still lists
    // them all.
    { const char *pref = lang_audio();
      if (pref[0] && nAudio > 1) {
        int i;
        for (i = 0; i < nAudio; i++) {
          if (!trackAudio[i].lang[0] || !lang_match(trackAudio[i].lang, pref)) continue;
          printf("[video] preferred audio: %s (track %d of %d)\n",
                 lang_name(trackAudio[i].lang), i + 1, nAudio);
          fflush(stdout);
          // Directly, and not via audioToLoad: that field is for RECOVERY (dead
          // pipeline) and overwriting it here would erase the track the person
          // had chosen before the drop. sourceInfo arrives with the pipeline
          // already loaded, so selectTrack applies now.
          if (audioToLoad < 0) video_choose_audio(i);
          break;
        }
      } }

    // THE PIPELINE DOESN'T GIVE SUBTITLE LANGUAGE. Measured on this TV, on a file with 43
    // subtitles: audioTrackInfo comes with "en"/"es"/"fr"/"it" and EVERY entry of
    // subtitleTrackInfo comes with "language":"(null)". There's no other field there — the info
    // doesn't come out of the pipeline, and the list became "Subtitle 1..43", which helps
    // nobody choose.
    //
    // The way to know is to read the file itself, which is what the browser does for free in
    // the web app. Fires a thread that downloads the first 2 MB via Range and reads the
    // Matroska Tracks element; when it comes back, matches by ordinal (mkv_match_subtitles) and
    // rewrites the labels. Doesn't block playback: if it fails, or the file isn't MKV, what was
    // there stays.
    { int missing = 0, i;
      for (i = 0; i < nSub; i++) if (!trackSub[i].lang[0]) missing = 1;
      // ONLY NOTES. What fires it is video_pump, when the buffer is healthy —
      // the probe competes with playback itself (same connection, same server)
      // and sourceInfo arrives exactly at the worst moment, with the pipeline
      // still filling the buffer. MEASURED on the TV: buffer short 1.6 s after
      // the read, dropping to 2.8 s and taking 9 s to recover.
      //
      // The subtitle language is in no hurry: it only matters when the owner
      // opens the tracks sheet.
      // MP4 never has Matroska Tracks: probing is guaranteed wasted traffic,
      // and it goes out on the SAME connection as the video.
      // The SAME download brings the CHAPTERS, and that's where the credits
      // marker comes from (creditsNamed -> video_credits). Tying the probe to
      // subtitle language left every MKV WITHOUT a subtitle track without a
      // marker (nSub==0, `faltando` stays 0): without a marker, the
      // next-episode card falls to the last-2-min rule and rises before the
      // credits — #34, back as #73. Tizen always probed every MKV
      // (video_tizen.c: mkvPending = !sourceMp4), and that's why the card gets
      // it right there.
      if (!sourceMp4) mkvPending = 1;
      else if (missing) milestone("mkv: fonte e MP4, sonda dispensada"); }
  }

  if (strstr(p, "videoInfo")) {
    sawVideo = 1;   // fecha o prazo do recuo de DV
    double v;
    v = numberOf(p, "\"width\":");      if (v > 0) vidW = (int)v;
    v = numberOf(p, "\"height\":");     if (v > 0) vidH = (int)v;
    v = numberOf(p, "\"frameRate\":");  if (v > 0) { vidRate = (int)v; vidRateReceived = 1; }
    v = numberOf(p, "\"bitRate\":");    if (v > 0) vidBits = (long)v;
    { const char *q = strstr(p, "\"scanType\":\"");
      if (q) { const char *f; q += 12; f = strchr(q, '"');
        if (f && f - q < (int)sizeof vidScan) {
          memcpy(vidScan, q, f - q); vidScan[f - q] = 0; } } }
    { const char *q = strstr(p, "\"hdrType\":\"");
      if (q) { const char *f; q += 11; f = strchr(q, '"');
        if (f && f - q < (int)sizeof vidHdr) {
          memcpy(vidHdr, q, f - q); vidHdr[f - q] = 0;
          // Along with what the SOURCE claimed. Alone, hdrType doesn't answer
          // the question that matters for MKV: "did we ask for Dolby Vision and
          // the TV delivered Dolby Vision, or did it downgrade to HDR10?".
          // Outside reports (Kodi, Plex, UMS) say webOS triggers native DV on
          // MP4 profiles 5 and 8 and falls to HDR10 on Matroska; this line is
          // what lets us confirm or refute that ON THIS TV, with measurement
          // instead of reputation.
          printf("[video] pipeline HDR: %s (source claimed DV=%d)\n",
                 vidHdr, dvRequest);
          // Also goes to the MILESTONES, which are readable on the device: the
          // stdout of the app launched by applicationManager goes nowhere, and
          // that's why this measurement — the only one that answers whether the
          // TV honored or downgraded Dolby Vision — only existed in theory.
          { char m[64];
            snprintf(m, sizeof m, "hdr do pipeline: %s (fonte DV=%d)",
                     vidHdr, dvRequest);
            milestone(m); } } } }
    // The Nuvio web that plays correctly passes these values on unchanged. For
    // DolbyVision it omits both blocks; buildVideoData does the same.
    { double x;
#define READ_SEI(name_str, dst) do { x = numberOf(p, "\"" name_str "\":"); if (x >= 0) dst = (long)x; } while (0)
      READ_SEI("displayPrimariesX0", seiX0); READ_SEI("displayPrimariesX1", seiX1);
      READ_SEI("displayPrimariesX2", seiX2); READ_SEI("displayPrimariesY0", seiY0);
      READ_SEI("displayPrimariesY1", seiY1); READ_SEI("displayPrimariesY2", seiY2);
      READ_SEI("whitePointX", seiWhiteX); READ_SEI("whitePointY", seiWhiteY);
      READ_SEI("minDisplayMasteringLuminance", seiMinLum);
      READ_SEI("maxDisplayMasteringLuminance", seiMaxLum);
      READ_SEI("maxContentLightLevel", seiMaxCLL);
      READ_SEI("maxPicAverageLightLevel", seiMaxFALL);
#undef READ_SEI
      x = numberOf(p, "\"colorPrimaries\":"); if (x >= 0) vuiPrim = (int)x;
      x = numberOf(p, "\"transferCharacteristics\":"); if (x >= 0) vuiTrans = (int)x;
      x = numberOf(p, "\"matrixCoeffs\":"); if (x >= 0) vuiMatrix = (int)x;
    }
  }
  if (strstr(p, "loadCompleted")) {
    milestone("video loadCompleted");
    // ORDER: tracks first, position after. Changing track restarts decoding in
    // the pipeline; doing that AFTER the seek would throw the position away.
    if (audioToLoad >= 0) {
      int a2 = audioToLoad; audioToLoad = -1;
      if (a2 > 0) video_choose_audio(a2);
    }
    if (subUrlToLoad[0]) {
      char u[1024];
      snprintf(u, sizeof u, "%s", subUrlToLoad);
      subUrlToLoad[0] = 0; subToLoad = -1;
      video_subtitle_external(u);
    } else if (subToLoad >= 0) {
      int l2 = subToLoad; subToLoad = -1;
      video_choose_subtitle(l2);
    }
    if (startLoad > 0.5) {
      char bi[192];
      double target = startLoad;
      startLoad = 0.0; startRetainedEm = 0;
      posSec = target;
      media_clock_seek(target, mediaNow());
      seekNow(target);
      snprintf(bi, sizeof bi, "{\"mediaId\":\"%s\"}", media);
      call("play", bi, soLog);
    }
    if (posToLoad > 1.0) {
      double target = posToLoad;
      posToLoad = 0.0;
      video_fetch(target);
      milestone("retomado apos queda do pipeline");
    }
    // The pipeline is new: the subtitle style doesn't survive the previous
    // load.
    applyStyle();
    ready = 1;
    if (heldNow && heldPlayed) video_pause(1);
    // From here on it is a paused film like any other.
    if (keepPaused) { keepPaused = 0; if (!holdAsked) heldNow = 0; }
    volumeSend();
    if (cronAsked && !cronLoad) {
      cronLoad = 1;
      printf("[video] load->loadCompleted %lums\n", msSinceRequest());
    }
    // The ACB bind goes on its own thread WITH PAUSES between steps.
    // Measured reason: each AcbAPI call is asynchronous (the service answers
    // over the bus) and firing everything in sequence made setMediaVideoData
    // arrive before register finished — the service answered "piplineID key
    // Error!!", stopped the sequence and never sent stopMute. Without stopMute
    // the video stays muted: black screen with normal audio. It's PER SESSION,
    // not once per process: without this the second playback inherits an ACB
    // pointing to the previous one's dead mediaId.
    if (acb && media[0]) bindPending = 1;
  }
  if (strstr(p, "bufferRange")) {
    double e = numberOf(p, "\"endTime\":");
    if (e >= 0) bufferSec = e;
  }
  // PAUSE FOR LACK OF DATA. The owner reported "it keeps pausing" and the
  // milestones recorded NOTHING — because filling and emptying the buffer
  // generates no event on this side, and such a pause doesn't go through
  // `paused` or an error. Without this the only thing left is guessing.
  //
  // Stamps how much buffer there was at that moment: it's the number that
  // separates "the source doesn't deliver" from "the decoder choked".
  if (strstr(p, "bufferingStart")) {
    char m[64];
    // Only the FIRST of a sequence stamps. uMS repeats bufferingStart while it
    // doesn't fill; restarting the clock on each repeat would give an eternal
    // "stalled 0 ms ago", which is exactly the case we want to detect.
    if (!bufferingSince) bufferingSince = SDL_GetTicks();
    media_clock_running(mediaNow(),0);
    snprintf(m, sizeof m, "buffering INICIO (buffer %+.1fs a frente)",
             bufferSec - posSec);
    milestone(m);
  }
  if (strstr(p, "bufferingEnd")) {
    char m[64];
    bufferingSince = 0;
    media_clock_running(mediaNow(),is_playing&&!pauseRequested);
    snprintf(m, sizeof m, "buffering FIM (buffer %+.1fs a frente)",
             bufferSec - posSec);
    milestone(m);
  }
  if (strstr(p, "playing")) {
    if (!is_playing) volumeSend();
    is_playing = 1;
    media_clock_running(mediaNow(),!bufferingSince&&!pauseRequested);
    if (acb && media[0]) {
      long task = 0;
      // WITH A SOURCE CROP, reapply the crop — and not the plain window. The
      // plain window over the crop gave back the whole frame: the trailer
      // (trailer.c) asked for the zoom before `playing`, this line undid it,
      // and the black bar came back (owner, 20/09/2026: "but it has the bar").
      if (fonX >= 0 && acbWindowCustom) {
        acbWindowCustomT(acb, fonX, fonY, fonW, fonH, dstX, dstY, dstW, dstH,
                        (dstX == 0 && dstY == 0 && dstW == 1920 && dstH == 1080), &task);
        printf("[video] crop reapplied with the stream already playing\n");
      } else {
        acbWindowT(acb, janX, janY, janW, janH,
                  (janX == 0 && janY == 0 && janW == 1920 && janH == 1080), &task);
        printf("[video] window reapplied with the stream already playing\n");
      }
      fflush(stdout);
    }
  }
  if (strstr(p, "paused")) {
    // Only stamps when it WASN'T us who paused: the owner's pause is expected,
    // a pause coming from the pipeline is the defect.
    if (is_playing && !pauseRequested) milestone("pausado PELO PIPELINE");
    is_playing = 0;
    media_clock_running(mediaNow(),0);
  }
  if (strstr(p, "endOfStream")) { is_playing = 0; media_clock_running(mediaNow(),0); finished = 1; milestone("endOfStream"); }

  // PIPELINE ERROR. There was no handling at all: when uMS refused a seek or
  // lost the source, the app simply stopped and nobody knew why — "I skipped
  // and it didn't continue anymore" is exactly the shape of that silence.
  // There's nothing to fix without knowing the cause, and the cause comes in
  // the event itself. A REAL ERROR, and not "errorCode: 0".
  //
  // The first version stamped everything that had `errorCode`, and uMS sends
  // that field in NORMAL responses — the milestones filled with `pipeline
  // error: errorText":"No Error"`, which is noise hiding the signal.
  if (strstr(p, "errorText") && !strstr(p, "\"No Error\"")) {
    const char *q = strstr(p, "errorText");
    char m[96];
    snprintf(m, sizeof m, "pipeline erro: %.60s", q);
    { const char *ec = strstr(p, "\"errorCode\":");
      int cod = ec ? atoi(ec + 12) : 0;
      if (cod) errorCode = cod; }
    { char *n2; for (n2 = m; *n2; n2++) if (*n2 == '\n' || *n2 == '\r') *n2 = ' '; }
    milestone(m);
    // PIPELINE DESTROYED. Measured twice on the owner's TV: ~71 s after a seek,
    // uMS answers "com.webos.pipeline.<id> is not running" and the video simply
    // stops — the app did NOTHING, and that's what they described as "I skipped
    // and it didn't continue anymore".
    //
    // Reloads the same source and goes back to where it was. It's not a fix of
    // the CAUSE (the pipeline dies from something between the seek and the
    // debrid source, which this side doesn't see), but of not leaving the owner
    // on a frozen screen. UNSUPPORTED AUDIO ISN'T A DEAD SOURCE. MEASURED in
    // log 1545 (webOS 5, 1.4.0, MKV 2160p HDR10 with EAC3 6ch): uMS sends
    // errorCode 200 "Audio Codec Not Supported" and carries on — loadCompleted,
    // currentTime moving to 1946 s. Marking `falhou` here made the channel
    // watchdog skip the source and the trailer consider itself dead with the
    // image playing; and the person, without sound, got no explanation. Now
    // it's a notice: the player shows that this source's audio doesn't play on
    // this TV.
    if (strstr(p, "\"errorCode\":200")) {
      audioNotSup = 1;
      milestone("audio nao suportado pela TV (errorCode 200): video segue");
    } else
    if (strstr(p, "is not running") && urlCurrent[0] && !recovering && recoverNoAdvance >= 2) {
      milestone("pipeline morreu de novo sem avancar: fonte falhou");
      failed = 1;
    } else
    if (strstr(p, "is not running") && urlCurrent[0] && !recovering) {
      recovering = 1;
      recoverNoAdvance++;
      // Dead again before the last reload got to its place: that place still counts, the
      // clock of a pipeline that never started says 0.
      resumeEm = posToLoad > 1.0 ? posToLoad : posSec;
      // SAVES THE CHOICES. The position alone isn't enough: the new pipeline is
      // born with track 0 and subtitles off.
      audioToLoad = audioCurrent;
      subToLoad   = subCurrent;
      snprintf(subUrlToLoad, sizeof subUrlToLoad, "%s", subUrlCurrent);
      milestone("pipeline morreu: recarregando");
    } else failed = 1;
  }
  // Before the position: the same message could carry both.
  if (strstr(p, "seekDone")) { milestone("seekDone"); media_clock_seek_done(mediaNow()); }
  { double v = numberOf(p, "\"currentTime\":");
    if (v >= 0) {
      double at = v / 1000.0;
      if (at > 0.0) recoverNoAdvance = 0;
      if (heardAt >= 0 && at != heardAt) moves = 1;
      heardAt = at;
      // Not while a seek is on its way: the TV still reports the place the film
      // left, and the bar would jump back there. See media_clock.h.
      if (media_clock_report(at,mediaNow(),is_playing&&!bufferingSince)) posSec = at;
      // First frame with progress: the real start number.
      if (cronAsked && !cronFrame && at > 0.0) {
        cronFrame = 1;
        printf("[video] load->first frame %lums\n", msSinceRequest());
        // #111 (LG 50UA73006LA, webOS 25): "starts with a black screen; changing
        // the aspect makes the image appear". Changing the aspect is the ONLY
        // thing that resends the crop, because video_window_source discards a
        // request equal to the previous one. CONSISTENT WITH the firmware
        // ignoring the crop that arrived before the first frame — NOT PROVEN,
        // there's no log from the reporter nor webOS 25 here. Reapplying the
        // last crop now is cheap (one call) and the log line says, in the next
        // log, whether it was accepted.
        cropNoFirstFrame();
        fflush(stdout);
      }
    } }
  { double v = numberOf(p, "\"duration\":");
    if (v >= 0) durSec = v / 1000.0; }
  return 1;
}

static int soLog(LSHandle *h, LSMessage *m, void *u) {
  (void)h; (void)u;
  printf("[video] %s\n", lsPayload(m)); fflush(stdout);
  return 1;
}

// ---- A FILM PLAYER OF OUR OWN IN PLACE OF LG'S (film_out.h) ----
//
// For a film out of an MKV with Dolby Vision or TrueHD, which LG's shows as HDR10 and plays
// without that track. It has an id of its own, "film-7", and what is asked of that id goes
// to it (call, callCtx). Its answers come as LG's do, so all else here is the same for both.
// When it can't, LG's player takes the same film at the same place (filmPump), and the
// address is remembered: it stays LG's until the app closes.
static int  filmAsk;             // the source that comes next may be one for it (video_set_film)
static int  filmMay;             // this one may
static int  filmOn;              // it has this session
static int  filmReadyFor;        // frames since it said what the film is
static char filmNot[6][512];     // addresses it gave back
static int  nFilmNot;
static char filmLeft[6][64];     // and why
static Uint32 filmLostAt;        // when the TV last took it away, 0 = never
static char     lgLoad[8192];    // what LG's player is to load, once the TV's decoder is free
static unsigned lgSession;       // for which session; 0 = nothing waits

static int loadAnswered(const char *p, unsigned mySession);
static int toLoad(LSHandle *h, LSMessage *m, void *u);
static void callCtx(const char *method, const char *load, Filter cb, void *ctx);

void video_set_film(int may) { filmAsk = may; }

static int filmWas(const char *url) {
  for (int i = 0; i < nFilmNot && i < 6; i++) if (!strncmp(filmNot[i], url, sizeof filmNot[0] - 1)) return i + 1;
  return 0;
}
static int filmAsked(const char *method, const char *load) {
  if (!strstr(load, "Id\":\"film-")) return 0;
  if (!filmOn) return 1;         // of one that is over
  if (!strcmp(method, "play")) film_play();
  else if (!strcmp(method, "pause")) film_pause();
  else if (!strcmp(method, "unload")) film_stop();
  else if (!strcmp(method, "seek")) film_seek(numberOf(load, "\"position\":") / 1000.0);
  else if (!strcmp(method, "selectTrack") && strstr(load, "\"audio\"")) film_audio((int)numberOf(load, "\"index\":"));
  else if (!strcmp(method, "setPlayRate") && fabs(numberOf(load, "\"playRate\":") - 1.0) > .001) film_hand_over();
  return 1;
}

// On the film's own thread, as LG's words come on the bus's.
static void filmTells(const char *json, unsigned who) {
  if (who != session) return;
  if (strstr(json, "\"mediaId\"")) {
    // It can begin anywhere, so it is told the place before it loads anything.
    const double to = posToLoad > 1.0 ? posToLoad : startLoad;
    if (to > 0.5) { posToLoad = startLoad = 0.0; posSec = to; media_clock_seek(to, mediaNow()); media_clock_seek_sent(); film_seek(to); }
    loadAnswered(json, who);
    return;
  }
  heard(json, who);
  if (!strstr(json, "sourceInfo")) return;
  // What LG's words have no place for, and readMkv finds out later for LG's player.
  for (int i = 0; i < nAudio; i++) {
    const FilmTrack *t = film_audio_track(i);
    VideoTrack *f = &trackAudio[i];
    if (!t) break;
    f->original = t->original || mkv_name_original(t->name);
    f->aside = t->commentary || mkv_name_aside(t->name);
    f->calledAtmos = strcasestr(t->name, "atmos") != NULL;
    if (!f->lang[0] || !strcmp(f->lang, "und")) snprintf(f->called, sizeof f->called, "%.23s", t->name);
    nameAudio(f);
  }
  // Loaded again: with the sound it had, from the start.
  if (audioToLoad >= 0) { const int a = audioToLoad; audioToLoad = -1; video_choose_audio(a); }
}

static void filmHeaders(const char **list, int max, char *copy, size_t size) {
  char *ctx = NULL;
  int n = 0;
  snprintf(copy, size, "%s", video_headers_current());
  for (char *l = strtok_r(copy, "\n", &ctx); l && n < max - 1; l = strtok_r(NULL, "\n", &ctx)) if (strchr(l, ':')) list[n++] = l;
  list[n] = NULL;
}
// 1 = ours plays it, or looks at whether it can; `load` waits for the case that it can't.
static int filmTakes(const char *url, const char *load, unsigned mySession) {
  const char *list[12];
  char copy[1024];
  if (!filmMay || noDVForced || speed != 1.0 || !expWin[0] || sourceMp4 || filmWas(url) || !settings_own_player() || !film_can()) return 0;
  filmHeaders(list, 12, copy, sizeof copy);
  snprintf(lgLoad, sizeof lgLoad, "%s", load); lgSession = 0;
  filmOn = 1; filmReadyFor = 0;
  milestone("film: a player of our own looks at it");
  film_start(&(FilmOrder){ url, list, expWin, filmTells, mySession });
  return 1;
}
static void filmEnds(void) {
  if (filmOn) film_stop();
  filmOn = 0; lgSession = 0;
}
static void filmGaveBack(void) {
  const int i = nFilmNot++ % 6;
  snprintf(filmNot[i], sizeof filmNot[0], "%.*s", (int)sizeof filmNot[0] - 1, urlCurrent);
  film_why(filmLeft[i], sizeof filmLeft[0]);
  if (nFilmNot > 600) nFilmNot = 6;
  film_stop(); filmOn = 0;
}

// The place on the screen again, for a picture that is new there (main thread).
static void placeAgain(void) {
  const int x = janX, y = janY, w = janW, h = janH;
  if (fonX >= 0) { cropNoFirstFrame(); return; }
  janX = -1;
  if (w > 0) video_window(x, y, w, h); else video_window(0, 0, 1920, 1080);
}

static void filmPump(void) {
  if (lgSession && film_gone()) {
    const unsigned mySession = lgSession;
    lgSession = 0;
    if (mySession == session) callCtx("load", lgLoad, toLoad, (void *)(uintptr_t)mySession);
  }
  if (!filmOn) return;
  switch (film_state()) {
    case FILM_READY:
      // A moment for the player to say where it goes on and with which sound: both are
      // decided from what was just told, and each costs a new load once it has begun.
      if (++filmReadyFor >= 4 && (!lang_audio_waits() || filmReadyFor > 90)) film_go();
      break;
    case FILM_NOT_OURS:          // nobody was told anything: LG's player starts as it always did
      milestone("film: one for LG's player");
      filmGaveBack();
      lgSession = session;
      return;
    case FILM_LOST:              // as when LG's pipeline is gone, see heard()
      if (!filmLostAt || SDL_GetTicks() - filmLostAt > 60000u) {
        filmLostAt = SDL_GetTicks();
        if (!filmLostAt) filmLostAt = 1u;
        film_stop(); filmOn = 0;
        heard("{\"error\":{\"errorCode\":0,\"errorText\":\"the film player is not running\"}}", session);
        return;
      }
      // fall through: twice in a minute is not another app in front
    case FILM_BROKEN: {
      const double at = film_at();
      const int audio = film_audio_lg(film_audio_now());
      milestone("film: back to LG's player");
      filmGaveBack();
      if (!reloadInner(pauseRequested)) { failed = 1; return; }
      audioToLoad = audio;
      if (at > 1.0) { posToLoad = at; posSec = at; media_clock_seek(at, mediaNow()); }
      return; }
  }
  if (film_place_due()) placeAgain();
  { const int a = film_audio_now(); if (a >= 0 && a < nAudio) audioCurrent = a; }
}

// LSCall with its OWN LSError, on the stack: that way no call shares the global
// ERRO with LSRegister or with another call on another thread. The failure now
// says the reason, and the message is freed (before it stayed allocated on each
// refusal).
static int lsCall2(const char *uri, const char *load, Filter cb, void *ctx,
                    const char *label2) {
  union { NvLsError e; char slack[256]; } er;
  unsigned long tok = 0;
  int ok;
  memset(&er, 0, sizeof er);
  if (lsErrorStart) lsErrorStart(&er);
  ok = lsCall(bus, uri, load, cb, ctx, &tok, &er);
  if (!ok) {
    const char *name_str = ls_reg_name_code(er.e.code);
    printf("[video] %s failed: code=%d (%s) msg=%.200s\n", label2, er.e.code,
           name_str ? name_str : "?", er.e.message ? er.e.message : "(empty)");
  }
  if (er.e.message && lsErrorFree) lsErrorFree(&er);
  return ok;
}

static void call(const char *method, const char *load, Filter cb) {
  char uri[128];
  if (filmAsked(method, load)) return;
  snprintf(uri, sizeof uri, "luna://com.webos.media/%s", method);
  lsCall2(uri, load, cb, NULL, method);
}

// Variant for callbacks that need to know which session they belong to. The
// context is an integer cast to a pointer; there's no allocation to leak nor
// memory whose lifetime could end before the asynchronous response.
static void callCtx(const char *method, const char *load, Filter cb,
                      void *ctx) {
  char uri[128];
  if (filmAsked(method, load)) return;
  snprintf(uri, sizeof uri, "luna://com.webos.media/%s", method);
  lsCall2(uri, load, cb, ctx, method);
}

// Call to ANOTHER service. The source crop does NOT live in com.webos.media: it answered `Unknown
// method "setDisplayWindow" for category "/"`, and the list from `ls-monitor -i com.webos.media`
// confirms it doesn't exist there. What has the window methods is com.webos.service.tv.display:
//
// "setDisplayWindow":       {"provides":["tv.management","private","tv.settings","all","public"]}
// "setCustomDisplayWindow": same
//
// setCustomDisplayWindow is the one that accepts the source along with the destination, which is
// the crop the zoom needs.
static void callEm(const char *service, const char *method,
                     const char *load, Filter cb) {
  char uri[160], rot[160];
  snprintf(uri, sizeof uri, "luna://%s/%s", service, method);
  snprintf(rot, sizeof rot, "%s/%s", service, method);
  lsCall2(uri, load, cb, NULL, rot);
}

static int toLoad(LSHandle *h, LSMessage *m, void *u) {
  (void)h;
  return loadAnswered(lsPayload(m), (unsigned)(uintptr_t)u);
}
static int loadAnswered(const char *p, unsigned mySession) {
  const char *q;
  char b[256];
  printf("[video] load: %s\n", p ? p : "(null)"); fflush(stdout);
  if (mySession != session) {
    printf("[video] old load ignored (session %u, current %u)\n",
           mySession, session);
    // A canceled load can still create a pipeline in uMS. Releasing that
    // resource avoids leaving the decoder busy when the user reopens the movie.
    char old[96] = "";
    if (p) js_text(p, NULL, "mediaId", old, sizeof old);
    if (old[0] && strcmp(old, media)) {
      snprintf(b, sizeof b, "{\"mediaId\":\"%s\"}", old);
      call("unload", b, soLog);
    }
    return 1;
  }
  if (!p || media[0]) return 1;
  q = strstr(p, "\"mediaId\":\"");
  if (!q) return 1;
  q += 11;
  { const char *f = strchr(q, '"');
    if (!f || f - q >= (int)sizeof media) return 1;
    memcpy(media, q, f - q); media[f - q] = 0; }

  snprintf(b, sizeof b, "{\"connectionId\":\"%s\"}", media);
  call("notifyForeground", b, soLog);
  snprintf(b, sizeof b, "{\"mediaId\":\"%s\"}", media);
  callCtx("subscribe", b, toEvent, (void *)(uintptr_t)mySession);
  snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"type\":\"video\",\"index\":0}", media);
  call("selectTrack", b, soLog);
  if (holdAsked || keepPaused) { heldNow = 1; heldPlayed = 0; heldEm = SDL_GetTicks(); pauseRequested = 1; return 1; }
  // With a start position, play waits for loadCompleted (seek first).
  if (startLoad > 0.5) { startRetainedEm = SDL_GetTicks(); if (!startRetainedEm) startRetainedEm = 1u; return 1; }
  snprintf(b, sizeof b, "{\"mediaId\":\"%s\"}", media);
  call("play", b, soLog);
  return 1;
}

void video_hold(int hold) {
  int was = heldNow;
  holdAsked = hold;
  if (hold) return;
  heldNow = 0;
  if (!was || !on || !media[0]) return;
  // Buffering while it stood still says nothing about how the source plays.
  if (bufferingSince) bufferingSince = SDL_GetTicks();
  if (ready) video_pause(0);
  else {
    char b[128];
    pauseRequested = 0;
    if (heldPlayed) return;
    snprintf(b, sizeof b, "{\"mediaId\":\"%s\"}", media);
    call("play", b, soLog);
  }
}

int video_play_em(const char *url, double seconds) {
  startRequest = seconds > 0.5 ? seconds : 0.0;
  return video_play(url);
}

static void *runLoop(void *u) { (void)u; loopRun(loop); return NULL; }

// The ACB REQUIRES a real callback. Passing NULL isn't ignored: on the first
// event it jumps to address 0 and the app dies with SIGSEGV at pc=0x0, far from
// where the NULL was written.
static void acbNotified(long h, long task, long event,
                         long estApp, long estPlays, int reply) {
  (void)h; (void)task;
  printf("[video] acb event=%ld app=%ld plays=%ld resp=%d\n",
         event, estApp, estPlays, reply);
  fflush(stdout);
}

#define YES(h, v, n) do { \
    *(void **)(&v) = dlsym(h, n); \
    if (!v) { printf("[video] missing %s\n", n); return 0; } \
  } while (0)

static int start(int auto_);
int video_start(void)      { return start(0); }
int video_start_auto(void) { return start(1); }
int video_log_denied(void) { return regDenied; }

static int start(int auto_) {
  void *L, *G, *A;
  if (on) return 1;
  if (!ls_reg_can_try(&regState, SDL_GetTicks(), auto_)) {
    if (ls_reg_gaveup(&regState) && !regWarnedGiveup) {
      regWarnedGiveup = 1;
      printf("[video] registration refused %d time(s) (%s): the trailer stops trying "
             "this session; play still tries\n", regState.failures,
             ls_reg_name_code(regState.lastCode)
               ? ls_reg_name_code(regState.lastCode) : "?");
      fflush(stdout);
    }
    return 0;
  }
  L = dlopen("libluna-service2.so.3", RTLD_NOW);
  if (!L) L = dlopen("libluna-service2.so", RTLD_NOW);
  G = dlopen("libglib-2.0.so.0", RTLD_NOW);
  A = dlopen("libAcbAPI.so.1", RTLD_NOW);
  if (!L || !G) { printf("[video] libs: %s\n", dlerror()); return 0; }
  if (!A) {
    // webOS 5+: without ACB, SDL's exported window is what pins the plane.
    // dlopen(NULL) returns the handle of the process ITSELF: libSDL2 is already
    // loaded (the binary links against it), so the symbols, when they exist,
    // are there. dlopen of another copy of SDL would give two states of it in
    // the same process. (RTLD_DEFAULT would do the same, but requires
    // _GNU_SOURCE.)
    void *me = dlopen(NULL, RTLD_NOW);
    printf("[video] no libAcbAPI (webOS 5+): trying the SDL exported window\n");
    *(void **)(&sdlExpCreate)    = dlsym(me, "SDL_webOSCreateExportedWindow");
    *(void **)(&sdlExpWindow)   = dlsym(me, "SDL_webOSSetExportedWindow");
    *(void **)(&sdlExpCrop)  = dlsym(me, "SDL_webOSExportedSetCropRegion");
    *(void **)(&sdlExpDestroy) = dlsym(me, "SDL_webOSDestroyExportedWindow");
    // The source crop is optional (it costs the zoom, not the image), the same
    // way AcbAPI_setCustomDisplayWindow is optional on the ACB path.
    if (!sdlExpCrop) printf("[video] no SDL_webOSExportedSetCropRegion; zoom unavailable\n");
    if (!sdlExpCreate || !sdlExpWindow) {
      printf("[video] this TV has neither ACB nor an exported window; no video path\n");
      return 0;
    }
    { const char *id = sdlExpCreate(0);   /* 0 = ..._TYPE_VIDEO */
      if (!id || !*id) { printf("[video] SDL_webOSCreateExportedWindow returned no id\n"); return 0; }
      snprintf(expWin, sizeof expWin, "%s", id);
      printf("[video] exported window: %s\n", expWin); }
  }

  YES(L, lsRegister, "LSRegister");
  YES(L, lsAttach,   "LSGmainAttach");
  YES(L, lsCall,     "LSCall");
  YES(L, lsPayload,  "LSMessageGetPayload");
  // Soft: without them the error just has no `magic` and isn't freed, as
  // before.
  *(void **)(&lsErrorStart) = dlsym(L, "LSErrorInit");
  *(void **)(&lsErrorFree) = dlsym(L, "LSErrorFree");
  // Soft like acbWindowCustom: only used to clean up a half-done registration;
  // missing in a lib can't cost the whole video.
  *(void **)(&lsUnregister) = dlsym(L, "LSUnregister");
  YES(G, loopNew,   "g_main_loop_new");
  YES(G, loopRun,  "g_main_loop_run");
  YES(G, loopStop,  "g_main_loop_quit");
  if (A) {
  YES(A, acbCreate,    "AcbAPI_create");
  YES(A, acbStart,  "AcbAPI_initialize");
  YES(A, acbSink,     "AcbAPI_setSinkType");
  YES(A, acbMedia,    "AcbAPI_setMediaId");
  YES(A, acbState,   "AcbAPI_setState");
  YES(A, acbWindow,   "AcbAPI_setDisplayWindow");
  // DOESN'T use SIM: if this TV's lib lacks the symbol, the app goes on without
  // zoom instead of not starting. The crop is useful, but not worth the whole
  // app.
  *(void **)(&acbWindowCustom) = dlsym(A, "AcbAPI_setCustomDisplayWindow");
  if (!acbWindowCustom) printf("[video] no AcbAPI_setCustomDisplayWindow; zoom unavailable\n");
  YES(A, acbDestroy, "AcbAPI_destroy");
  YES(A, acbConnect, "AcbAPI_connectDass");
  YES(A, acbVideoData, "AcbAPI_setMediaVideoData");
  // DOESN'T use SIM, for the same reason as AcbAPI_setCustomDisplayWindow just
  // above. webosbrew's firmware dumps show AcbAPI_setMediaAudioData missing on
  // webOS 3.4.0 (W16N, 2016) and present on 3.9.2 and 4.10. With SIM the
  // missing symbol brought down the whole video_start() and the 2016 TV had NO
  // video path because of a diagnostic printf.
  *(void **)(&acbAudioData) = dlsym(A, "AcbAPI_setMediaAudioData");
  if (!acbAudioData) printf("[video] no AcbAPI_setMediaAudioData; going on without it\n");
  }

  // The name MUST match the pattern of the app's LS2 role (allowedNames:
  // "com.webos.media.client.*"). Any other name is refused by the hub and
  // nothing after that happens.
  //
  // The fixed name is what uMS expects day to day. After a deploy that kills
  // the process without video_end(), the hub still holds that name for a while
  // and the new start falls into "LSRegister refused" forever on the fixed
  // name. The PID suffix is the same allowed pattern and frees the
  // trailer/player without waiting for the hub to release the ghost
  // registration.
  //
  // The alternative name is still tried on any refusal: it's unknown with which
  // code the deploy case (which motivated the suffix) was refused, because the
  // log didn't read the code properly. What limits the cost is the policy
  // above.
  bus = NULL;
  errorClear();
  if (!lsRegister("com.webos.media.client.nuvio", &bus, ERROR)) {
    char alt[64];
    logErrorLs("LSRegister nome fixo recusado");
    snprintf(alt, sizeof alt, "%s.%d", "com.webos.media.client.nuvio", (int)getpid());
    printf("[video] trying %s\n", alt);
    bus = NULL;
    errorClear();
    if (!lsRegister(alt, &bus, ERROR)) {
      int cod = ERROR_U.e.code;
      logErrorLs("LSRegister recusado");
      if (!regState.failures) logContextLs();
      ls_reg_failed(&regState, cod, SDL_GetTicks());
      if (cod == LSR_PERMISSION) regDenied = 1;
      errorClear();
      bus = NULL;
      return 0;
    }
  }
  if (!loop) loop = loopNew(NULL, 0);
  errorClear();
  if (!lsAttach(bus, loop, ERROR)) {
    logErrorLs("attach falhou");
    // Returns the name to the hub: without this the registration stays stuck
    // and the NEXT attempt of video_start falls into "LSRegister refused"
    // forever.
    errorClear();
    if (lsUnregister) lsUnregister(bus, ERROR);
    errorClear();
    bus = NULL;
    ls_reg_failed(&regState, 0, SDL_GetTicks());
    return 0;
  }
  errorClear();
  ls_reg_gave_right(&regState);
  regDenied = 0;
  // Its own loop: LS2 requires a spinning GMainLoop, and spinning it in the
  // drawing loop would cost frames. The responses arrive on this thread and
  // only touch simple variables, read by the drawing without a lock.
  pthread_create(&thread, NULL, runLoop, NULL);

  if (A) {
    readSettingsAcb();
    acb = acbCreate();
    acbStartT(acb, kindPlayer, NV_APP_ID, (void *)acbNotified);
    acbSinkT(acb, kindSink);
  }
  on = 1;
  tvMuteRestore();
  // The TV's memory level, logged on every change: if webOS closes the app
  // under memory pressure, the log shows the level climbing first.
  callEm("com.webos.memorymanager", "getCurrentMemState", "{\"subscribe\":true}", toMemory);
  printf("[video] ready (webOS %d, acb=%ld, window=%s)\n",
         webosBigger(), acb, expWin[0] ? expWin : "-");
  fflush(stdout);
  return 1;
}

// --- automatic Dolby Vision fallback ---------------------------------------
//
// MEASURED on the OLED65C9, two DV files in MKV:
// file A: without DolbyHdrInfo plays in HDR10; WITH the block engages Dolby
// Vision.
// file B: without the block plays normally (HDR10, with image); WITH the block
// ONLY THE AUDIO remains, and the pipeline never reports videoInfo.
// Tested 8/"single" and 7/"dual" on file B: both break the same way.
//
// Since we don't demux, there's no way to know beforehand which of the two cases
// the source falls into — declaring blindly gains DV on one file and loses the
// IMAGE on the other, which is a bad trade. So the declaration becomes a BET WITH
// A DEADLINE: if the pipeline doesn't report videoInfo within NV_DV_DEADLINE_MS,
// reload the same URL without the block. The cost is a few seconds on the file
// that doesn't accept it; the gain is never being without an image because of a
// claim of ours.
#define NV_DV_DEADLINE_MS 7000


// --- subtitle language read from the file itself -----------------------------
// See the note at the trigger point, just below the sourceInfo parse. CREDITS
// START, in seconds, or 0 when the file doesn't say.
//
// Comes from the final Matroska chapter, read in the SAME 320 KB download that
// already fetched the tracks. It's the "correct marker" that was missing:
// without it, when the credits start can only be guessed, and the guess misses
// by minutes — too early steals the ending, too late appears with the credits
// already rolling. Two values, not one: the NAME one is conclusive as soon as
// read; the POSITIONAL one depends on the duration, which is almost always
// still 0 when the header finishes being read (the MKV thread runs alongside
// the video session opening). Fixing the positional one there would always give
// 0, and the rule would exist without ever applying.
static double creditsNamed;   // chapter that identifies itself as credits
static double creditsLast;    // inicio do ultimo capitulo, seja qual for

double video_credits_named(void) { return creditsNamed; }
double video_credits(void) {
  double dur;
  if (creditsNamed > 1.0) return creditsNamed;
  dur = video_duration();
  // The last chapter only counts as credits if it starts in the last quarter:
  // on a disc with a chapter every five minutes, the last one is just some
  // scene.
  if (creditsLast > 1.0 && dur > 1.0 && creditsLast > dur * 0.75)
    return creditsLast;
  return 0.0;
}

static void *readMkv(void *arg) {
  MkvTrack fx[MKV_MAX_TRACKS];
  MkvCap   caps[MKV_MAX_CAPS];
  char url[sizeof urlCurrent];
  int n, i, j, matched = 0, nCaps = 0;
  (void)arg;

  snprintf(url, sizeof url, "%s", urlCurrent);

  n = mkv_tracks_e_caps(url, fx, MKV_MAX_TRACKS, caps, MKV_MAX_CAPS, &nCaps);
  if (nCaps > 0) {
    creditsNamed = mkv_credits_named(caps, nCaps);
    creditsLast  = nCaps > 1 ? caps[nCaps - 1].start : 0.0;
    printf("[mkv] %d chapters; named credits at %.0fs, last \"%s\" at %.0fs\n",
           nCaps, creditsNamed, caps[nCaps - 1].name_str, creditsLast);
    fflush(stdout);
  }
  if (n < 1) {
    // Without this the only signal was a stdout line, which on the TV goes
    // nowhere — and the list stayed at "Subtitle 1, Subtitle 2" without anyone
    // knowing whether the file isn't MKV, the Range failed or the header goes
    // past the 2 MB we download.
    milestone("mkv: nenhuma faixa lida (nao e MKV, ou Range falhou)");
    threadMkvLive = 0; return NULL;
  }

  // NO MUTEX, on purpose: this file has none. trackSub is already written by
  // the luna response thread and read by the drawing without any lock, and
  // introducing a lock only here would give false safety — it would protect the
  // write and not the read. The possible damage is a label read halfway in ONE
  // frame; that's why each field is filled at once, with a single snprintf, and
  // the label (which is what shows) is written LAST, after the language.
  //
  // The LG sourceInfo's trackNum is the ORDINAL among the file's subtitles, NOT
  // the Matroska TrackNumber (#92, measured: see mkv_match_subtitles). This
  // note said the opposite, and matching by TrackNumber shifted everything: the
  // TV's subtitle N got the codec and language of TrackEntry number N — the
  // first matched nothing (no ASS badge, drawn by the TV), the second became
  // the video, the third the audio, and from there on each took what belonged
  // to the subtitle three positions before. mkvass harvested that same wrong
  // track: the report's "Italian" played the English lines.
  // Image tracks appended by an earlier read of this source (numero < 0, at the
  // end) are not the TV's: drop them before matching, they come back below.
  { int k = 0;
    while (k < nSub && trackSub[k].number >= 0) k++;
    nSub = k; }
  // AUDIO WITHOUT A LANGUAGE. The TV gives the one the file writes down and nothing else:
  // "(null)" for a track that has only a name. tracks.c picks again with what comes in here.
  { const char *codec[NV_TRACK_MAX], *lang[NV_TRACK_MAX];
    int idx[NV_TRACK_MAX], na = nAudio < NV_TRACK_MAX ? nAudio : NV_TRACK_MAX;
    for (i = 0; i < na; i++) { codec[i] = trackAudio[i].codec; lang[i] = trackAudio[i].lang; }
    { int all = 0, truehd = 0;
      for (j = 0; j < n; j++) { all += fx[j].kind == 2; truehd |= mkv_truehd(&fx[j]); }
      fileTrueHD = truehd && nAudio < all; }
    if (mkv_match_audio(fx, n, codec, lang, na, idx)) for (i = 0; i < na; i++) {
      VideoTrack *f = &trackAudio[i];
      const MkvTrack *m = &fx[idx[i]];
      f->original = m->original || mkv_name_original(m->name_str);
      f->aside = mkv_name_aside(m->name_str);
      f->calledAtmos = strcasestr(m->name_str, "atmos") != NULL;
      if (audio_kind(m->codec) == AK_EAC3) snprintf(f->codec, sizeof f->codec, "%s", m->codec);
      if (!f->lang[0] || !strcmp(f->lang, "und")) {
        if (m->lang[0] && !m->assumed && strcmp(m->lang, "und")) snprintf(f->lang, sizeof f->lang, "%s", m->lang);
        else snprintf(f->called, sizeof f->called, "%.23s", m->name_str);
      }
      nameAudio(f);
    } }
  { int tv[NV_TRACK_MAX], idx[NV_TRACK_MAX], mode, nt = nSub;
    if (nt > NV_TRACK_MAX) nt = NV_TRACK_MAX;
    for (i = 0; i < nt; i++) tv[i] = trackSub[i].number;
    mode = mkv_match_subtitles(fx, n, tv, nt, idx);
    // DIAGNOSTICS that were missing in #92: without the two lists side by side
    // in the log, the shift looked like "the TV draws badly" and nobody saw it
    // was the app.
    { int nFile = 0;
      for (j = 0; j < n; j++) {
        if (fx[j].kind == 17) nFile++;
        printf("[mkv] track num=%d type=%d codec=%s lang=%s name=%s\n", fx[j].number,
               fx[j].kind, fx[j].codec, fx[j].lang[0] ? fx[j].lang : "-",
               fx[j].name_str[0] ? fx[j].name_str : "-");
      }
      // The COUNTS go in the line: "none" with tv != file is the TV hiding (or
      // the 320 KB excerpt cutting) tracks — and in that case NO ASS track goes
      // to the app's overlay, they all stay with the TV.
      printf("[mkv] TV subtitles vs file: mode=%s (tv=%d, file=%d, TV list %s)\n",
             mode == MKV_MATCH_ORDINAL ? "ordinal" : mode == MKV_MATCH_NUMBER ? "trackNumber" :
             mode == MKV_MATCH_NO_IMAGE ? "no image" : "none",
             nt, nFile, nSub > NV_TRACK_MAX ? "CUT at NV_FAIXA_MAX" : "whole");
      if (mode == MKV_MATCH_NOTHING && nt > 0) {
        char m[96];
        snprintf(m, sizeof m, "mkv: legendas nao casaram (tv=%d, arquivo=%d): ASS fica com a TV", nt, nFile);
        milestone(m);
      } }
    for (i = 0; i < nt; i++) {
      VideoTrack *f = &trackSub[i];
      int alreadyHasLang = f->lang[0] != 0, ordinal = -1, k;
      const MkvTrack *m;
      j = idx[i];
      printf("[mkv]   tv[%d] trackNum=%d idiomaTV=%s -> %s%d %s %s\n", i, f->number,
             f->lang[0] ? f->lang : "-", j >= 0 ? "num=" : "no pair", j >= 0 ? fx[j].number : 0,
             j >= 0 ? fx[j].codec : "", j >= 0 && fx[j].lang[0] ? fx[j].lang : "");
      if (j < 0) continue;
      m = &fx[j];
      for (k = 0; k < j; k++) if (fx[k].kind == 17) ordinal++;
      ordinal++;
      // Codec and ordinal ALWAYS go in (the sheet marks the ASS track by codec
      // and mkvass harvests by ordinal); language and name only when the TV's
      // sourceInfo brought no language.
      snprintf(f->codec, sizeof f->codec, "%s", m->codec);
      f->ordinalMkv = ordinal;
      f->numberMkv = m->number;
      f->forced = m->forced;
      if (alreadyHasLang) continue;
      if (m->lang[0] && strcmp(m->lang, "und")) {
        snprintf(f->lang, sizeof f->lang, "%s", m->lang);
        matched++;
      }
      // The track NAME ("Forced", "SDH", "Full") is what separates two
      // subtitles of the SAME language. Without it the owner sees "Portuguese"
      // three times and chooses in the dark — and that's exactly the list they
      // complained about.
      if (m->name_str[0])
        snprintf(f->label2, sizeof f->label2, "%s%s%s",
                 f->lang[0] ? i18n(lang_name(f->lang)) : "",
                 f->lang[0] ? "  \xc2\xb7  " : "", m->name_str);
      else if (f->lang[0])
        snprintf(f->label2, sizeof f->label2, "%s", i18n(lang_name(f->lang)));
    }
    fflush(stdout); }
  // PGS (Blu-ray/remux): LG's pipeline does not list image subtitles at all.
  // The app decodes and draws them (pgs.c/imgsub via subtitle_engine.c), so
  // they join the end of the list with a negative numero (never sent to
  // selectTrack) and the file's TrackNumber for the subtitle service.
  { int ord = -1, fresh_ones = 0;
    for (j = 0; j < n && nSub < NV_TRACK_MAX; j++) {
      VideoTrack *f;
      if (fx[j].kind != 17) continue;
      ord++;
      if (strcmp(fx[j].codec, "S_HDMV/PGS")) continue;
      for (i = 0; i < nSub; i++) if (trackSub[i].numberMkv == fx[j].number) break;
      if (i < nSub) continue;
      f = &trackSub[nSub];
      memset(f, 0, sizeof *f);
      f->number = -1 - fresh_ones;
      f->ordinalMkv = ord;
      f->numberMkv = fx[j].number;
      f->forced = fx[j].forced;
      snprintf(f->codec, sizeof f->codec, "%s", fx[j].codec);
      if (fx[j].lang[0] && strcmp(fx[j].lang, "und"))
        snprintf(f->lang, sizeof f->lang, "%s", fx[j].lang);
      if (fx[j].name_str[0])
        snprintf(f->label2, sizeof f->label2, "%s%s%s",
                 f->lang[0] ? i18n(lang_name(f->lang)) : "",
                 f->lang[0] ? "  \xc2\xb7  " : "", fx[j].name_str);
      else if (f->lang[0])
        snprintf(f->label2, sizeof f->label2, "%s", i18n(lang_name(f->lang)));
      else
        snprintf(f->label2, sizeof f->label2, i18n("Subtitle %d"), nSub + 1);
      nSub++; fresh_ones++;
      printf("[mkv] PGS num=%d lang=%s name=%s: drawn by the app\n", fx[j].number,
             f->lang[0] ? f->lang : "-", fx[j].name_str[0] ? fx[j].name_str : "-");
    }
    if (fresh_ones) { char m[64]; snprintf(m, sizeof m, "mkv: %d legendas PGS na lista", fresh_ones); milestone(m); } }
  { char m[64];
    snprintf(m, sizeof m, "mkv: %d faixas lidas, %d legendas com idioma", n, matched);
    milestone(m); }
  printf("[mkv] %d subtitles got a language\n", matched);
  fflush(stdout);
  threadMkvLive = 0;
  return NULL;
}

static long  msOfLoad = 0;

static long nowMs(void) {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static int playInner(const char *url, int withDV);

int video_play(const char *url) {
  keepPaused = 0;
  isPrivate = privateAsk; privateAsk = 0;
  isHls = hlsAsk; hlsAsk = 0;
  hlsStart = hlsStartAsk; hlsStartAsk = 0;
  filmMay = filmAsk; filmAsk = 0;   // a trailer after a film is none
  tvMuteWants = 0;   // a new source plays with sound unless the trailer asks again
  startLoad = startRequest; startRequest = 0.0; startRetainedEm = 0;
  vidRateReceived = 0;
  volTarget = -1;   // a new source starts at the pipeline's volume until asked
  // Each source starts at normal speed.
  speed = velSent = 1.0;
  media_clock_rate(mediaNow(), 1.0);
  dvIndented = 0;
  failed = 0; finished = 0; audioNotSup = 0; errorCode = 0;
  // NEW SOURCE, new decision: the "no HDR" was about the previous file.
  noDVForced = 0;
  // New title: the previous one's marker doesn't apply. Without this a movie
  // without chapters would inherit the credits of the movie before — and the
  // panel would rise at a time with no relation at all to what's playing.
  creditsNamed = creditsLast = 0.0;
  snprintf(urlCurrent, sizeof urlCurrent, "%s", url ? url : "");
  return playInner(url, 1);
}

// The same source on a new pipeline, with the tracks and the speed it had. The choices are
// kept here because video_stop, inside, forgets them (every reload came back with track 0).
static int reloadInner(int paused) {
  int audio = audioCurrent, sub = subCurrent;
  char subUrl[sizeof subUrlToLoad];
  int ok;
  snprintf(subUrl, sizeof subUrl, "%s", subUrlCurrent);
  finished = 0;
  keepPaused = paused;
  ok = playInner(urlCurrent, !noDVForced);
  if (!ok) { keepPaused = 0; return 0; }
  audioToLoad = audio;
  subToLoad = sub;
  snprintf(subUrlToLoad, sizeof subUrlToLoad, "%s", subUrl);
  velSent = 1.0;
  return 1;
}
void video_recover_by_app(int yes) { recoverByApp = yes; }
int  video_lost(void) { return recovering; }
int  video_reload(int paused) {
  if (!urlCurrent[0]) return 0;
  milestone(paused ? "source reloaded, paused" : "source reloaded");
  return reloadInner(paused);
}

// Called once per frame. Exists only for the deadline above: without it the
// fallback would depend on the user noticing there's no image and leaving the
// screen.
void video_pump(void) {
  tvMutePump();
  velPump();
  filmPump();
  // The ACB takes about 1.5 s to bind a session. If the user leaves and reopens
  // in that interval, the new loadCompleted finds bindLive=1. Before it simply
  // gave up forever; now the request stays pending.
  if (bindPending && !bindLive && acb && media[0]) {
    bindPending = 0;
    bindLive = 1;
    if (pthread_create(&threadBind, NULL, attachPlan, NULL) == 0)
      pthread_detach(threadBind);
    else {
      bindLive = 0;
      bindPending = 1;
    }
  }
  // MKV PROBE only with buffer slack. 20 s ahead is the sign the source is
  // delivering faster than the decoder consumes, and therefore that there's
  // spare bandwidth for the header's 320 KB.
  //
  // With the start of the file ALREADY READ by mkvass's prefetch (#92, v1.4.7)
  // the
  // probe costs no network: fires right away, and the automatic subtitle
  // decides at sourceInfo instead of waiting for the 20 s of buffer.
  if (mkvPending && !threadMkvLive && urlCurrent[0] &&
      (bufferSec - posSec >= (filmOn && ready ? 5.0 : 20.0)))   // ours holds fewer seconds of a big film
    video_probe_mkv_now();
  // Released in the very moment the load answered, on the other thread.
  if (heldNow && !holdAsked && !keepPaused) video_hold(0);
  if (heldNow && !heldPlayed && !ready && !filmOn && media[0] && SDL_GetTicks() - heldEm >= HOLD_WAIT_MS) {
    char b[128];
    heldPlayed = 1;
    milestone("held start without loadCompleted: plays, then pauses");
    snprintf(b, sizeof b, "{\"mediaId\":\"%s\"}", media);
    call("play", b, soLog);
  }
  if (startRetainedEm && startLoad > 0.5 && media[0] &&
      SDL_GetTicks() - startRetainedEm >= 2500u) {
    char b[192];
    double target = startLoad;
    startLoad = 0.0; startRetainedEm = 0;
    milestone("play retido sem loadCompleted: toca e busca");
    snprintf(b, sizeof b, "{\"mediaId\":\"%s\"}", media);
    call("play", b, soLog);
    video_fetch(target);
  }
  // Pending seek that has already rested.
  if (seekEm && SDL_GetTicks() >= seekEm) {
    Uint32 q = seekEm; seekEm = 0; (void)q;
    seekNow(seekTarget);
  }
  // RECUPERACAO DO PIPELINE, no fio principal. Ver a nota em `recuperando`.
  if (recovering && !recoverByApp) {
    double target = resumeEm;
    recovering = 0;
    int attempts = recoverNoAdvance;   // video_stop inside zeroes it
    milestone("recarregando a fonte");
    int ok = reloadInner(pauseRequested);
    recoverNoAdvance = attempts;
    if (ok && target > 1.0) {
      // The seek only applies after the load; saving the target and letting
      // loadCompleted apply it avoids sending a position to a pipeline that
      // doesn't exist yet.
      posToLoad = target;
      // Meanwhile the bar stands where the film goes back to, not at zero.
      posSec = target;
      media_clock_seek(target, mediaNow());
    }
  }
  // The deadline fallback was REMOVED for not working: the trigger was "the
  // pipeline didn't report videoInfo", and uMS reports videoInfo, sourceInfo
  // and loadCompleted normally even on files left without an image. Measured:
  // videoInfo 3840x1606 hdrType=DolbyVision and loadCompleted in 3212ms, black
  // screen with audio running. There's no DISPLAYED FRAME signal in uMS —
  // currentTime advances pulled by the audio.
  //
  // The function stays because the per-frame beat is useful as soon as a better
  // signal exists (frame counter, or the profile itself read from the MKV).
  (void)dvInLoad; (void)dvIndented; (void)sawVideo;
  (void)msOfLoad; (void)urlCurrent; (void)nowMs; (void)playInner;
}

// HEADERS REQUIRED BY THE ADDON, see video.h.
static char cabsHttp[1024];
void video_set_headers(const char *cabs) {
  snprintf(cabsHttp, sizeof cabsHttp, "%s", cabs ? cabs : "");
}
const char *video_headers_current(void) { return cabsHttp; }

// Builds the load payload's "httpHeader" from the "Name: value" lines.
//
// WHERE THIS KEY COMES FROM, since it isn't in public documentation: it was
// read on the device itself. In /usr/lib/libcbe.so, umediaclient_impl.cc's
// media_option table has "httpHeader" between "usePipelinePreload" and
// "bufferControl" — sibling of "useSeekableRanges" and "bufferControl", which
// are exactly the ones this payload already uses and that work. And
// /usr/lib/libpf-1.0.so consumes PF_HTTP_HEADER_REFERRER,
// PF_HTTP_HEADER_USER_AGENT and PF_HTTP_HEADER_COOKIES, which are the three
// fields below.
//
// A METHOD THAT DIDN'T WORK, recorded so nobody repeats it: searching for the
// keys in the umediaserver binary gives ZERO — and also gives zero for
// "bufferControl" and "useSeekableRanges", which provably work. What parses is
// libcbe, not umediaserver. And `luna-send` over ssh prints NO response at all
// on this TV, not even from getSystemTime, so it doesn't work as a probe
// either.
static void buildHttpHeader(char *dst, unsigned size) {
  char copy[1024], ref[320], ua[320], ck[320];
  char *l, *ctx = NULL;
  int some = 0;
  dst[0] = 0; ref[0] = 0; ua[0] = 0; ck[0] = 0;
  if (!cabsHttp[0]) return;
  snprintf(copy, sizeof copy, "%s", cabsHttp);
  for (l = strtok_r(copy, "\n", &ctx); l; l = strtok_r(NULL, "\n", &ctx)) {
    char *d = strchr(l, ':');
    char *v;
    if (!d) continue;
    *d = 0;
    v = d + 1;
    while (*v == ' ') v++;
    if (!strcasecmp(l, "referer") || !strcasecmp(l, "referrer"))
      snprintf(ref, sizeof ref, "%s", v);
    else if (!strcasecmp(l, "user-agent"))
      snprintf(ua, sizeof ua, "%s", v);
    else if (!strcasecmp(l, "cookie") || !strcasecmp(l, "cookies"))
      snprintf(ck, sizeof ck, "%s", v);
    // Origin and anything else stay out: libpf only consumes these three, and
    // inventing a field in the payload is the kind of thing uMS silently
    // ignores.
  }
  if (!ref[0] && !ua[0] && !ck[0]) return;
  // THE RIGHT FORM IS THE NESTING, and it was MEASURED on the C9 on 18/09 —
  // there's no public documentation of this.
  //
  // What works is  option.transmission.httpHeader.referer . I tested six forms
  // on the device, all with the same channel and the same Referer, and only this
  // one makes the pipeline play:
  //
  // {"httpHeader":{"referer":...}}                  -> errorCode 203
  // {"httpHeader":"Referer: ..."}                   -> errorCode 203
  // {"httpHeader":{"Referer":...}}  (uppercase)     -> errorCode 203
  // {"referer":...} loose in option                 -> errorCode 203
  // {"option":{"httpHeader":{...}}}                 -> errorCode 203
  // {"transmission":{"httpHeader":{"referer":...}}} -> errorCode 0, PLAYS
  //
  // "errorCode 203" is "AV Type Not Founded": the pipeline fetched the 403 page
  // instead of the video. With the right form the log shows the buffer rising
  // (endTime 0 -> 5 -> 11 -> 17 -> 23 s) and no error line after the load.
  //
  // The name "httpHeader" came from libcbe.so's media_option table and the
  // fields from libpf-1.0.so's PF_HTTP_HEADER_REFERRER/_USER_AGENT/_COOKIES.
  // What
  // was missing was the parent: "transmission", which is in the same table.
  //
  // MEASURED: only "referer" was proven playing. "userAgent" and "cookies" go
  // along because libpf consumes them with the same prefix, but there's no case
  // here that depends on them — if an addon ever requires them, check before
  // assuming.
  { int u = snprintf(dst, size, "\"transmission\":{\"httpHeader\":{");
    if (ref[0]) { u += snprintf(dst + u, size - u, "%s\"referer\":\"%s\"", some++ ? "," : "", ref); }
    if (ua[0])  { u += snprintf(dst + u, size - u, "%s\"userAgent\":\"%s\"", some++ ? "," : "", ua); }
    if (ck[0])  { u += snprintf(dst + u, size - u, "%s\"cookies\":\"%s\"", some++ ? "," : "", ck); }
    snprintf(dst + u, size - u, "}},");
  }
  if (!isPrivate) { printf("[video] httpHeader no load: %s\n", dst); fflush(stdout); }
}

static int playInner(const char *url, int withDV) {
  // 8 KB AND NOT 2: the source URL goes up to 4096 (Stream.url) and Pluto TV's
  // carries ~1.7 KB of query with a JWT. With 2048 snprintf CUT the JSON in the
  // middle and uMS answered `Method "load" for category "/" was not handled` —
  // which reads as "the service vanished", not as "I sent half a JSON".
  // MEASURED on the C9 on 18/09 with two Pluto channels. The size check just
  // below turns the next overflow into a named error.
  char load[8192], way[4400];
  unsigned mySession;
  if (!on && !video_start()) return 0;
  video_stop();
  mySession = ++session;
  sawVideo = 0; heardAt = -1; moves = 0;
  // The applied rectangle belongs to the SESSION: without resetting, a new
  // session computing the same rect would fall into "it's already that" and
  // never send anything to the plane. (noUms is NOT reset: if this TV doesn't
  // understand the source crop, it won't start understanding on the next title,
  // and insisting only risks the image again.)
  fonX = -1; dstX = dstY = dstW = dstH = -1;
  posSec = durSec = bufferSec = 0; is_playing = ready = 0; media[0] = 0;
  media_clock_sample(0,mediaNow(),0);
  bufferingSince = 0;
  nAudio = nSub = 0; audioCurrent = 0; subCurrent = -1; saidTrack = -1; saidAtmos = audioHeard = fileTrueHD = 0;
  subUrlCurrent[0] = 0; mkvPending = 0;
  snprintf(vidHdr, sizeof vidHdr, "none");
  seiX0 = seiX1 = seiX2 = seiY0 = seiY1 = seiY2 = 0;
  seiWhiteX = seiWhiteY = seiMinLum = seiMaxLum = seiMaxCLL = seiMaxFALL = 0;
  vuiPrim = vuiTrans = vuiMatrix = 2;
  // The chosen source's DV claim survives the reset: it's what the bind
  // describes to tv.display. Without it, every session would be born "none".
  vidDV = dvRequest;
  cronAsked = 1; cronLoad = 0; cronFrame = 0;
  clock_gettime(CLOCK_MONOTONIC, &t0Request);
  // windowId "window_id_dummy" is NOT decoration: with an empty string the load
  // answers returnValue:true, allocates a mediaId and never fetches the file. Silent
  // failure.
  // DolbyHdrInfo: this is how Kodi announces Dolby Vision to this same pipeline
  // (xbmc/cores/VideoPlayer/MediaPipelineWebOS.cpp):
  // contents["DolbyHdrInfo"]["encryptionType"] = "clear"
  // contents["DolbyHdrInfo"]["profileId"]      = dovi.dv_profile
  // contents["DolbyHdrInfo"]["trackType"]      = el_present_flag ? "dual" : "single"
  //
  // A DIFFERENCE THAT MAY INVALIDATE ALL OF THIS, and that's why it's an EXPERIMENT:
  // Kodi demuxes with ffmpeg and DELIVERS BUFFERS via option.externalStreamingInfo,
  // where that block lives. We pass a URI and the TV does HTTP, demux and decode.
  // Declaring the block in URI mode may be silently ignored — and the only way to know
  // is to measure the hdrType that comes back.
  //
  // profileId 8 / "single" is what Kodi declares AFTER converting profile 7, not what
  // the file has. Since we don't demux, we don't know the real profile; that's why the
  // values are adjustable by environment variable so 7/"dual" can be tested against
  // 8/"single" on the same file without recompiling.
  char dolby[192] = "";
  dvInLoad = 0;
  if (dvRequest && withDV) {
    // The values also come from /tmp/nuvio-dv.conf ("<profile> <track>", e.g.:
    // "7 dual"), because the app is launched by SAM and you can't pass an
    // environment variable through there. Without the file, the environment
    // applies and then the default.
    static char pFile[16], tFile[16];
    const char *profile = getenv("NUVIO_DV_PROFILE");
    const char *track = getenv("NUVIO_DV_TRACK");
    { FILE *f = fopen("/tmp/nuvio-dv.conf", "r");
      if (f) {
        pFile[0] = tFile[0] = 0;
        if (fscanf(f, "%15s %15s", pFile, tFile) >= 1) {
          if (pFile[0]) profile = pFile;
          if (tFile[0]) track = tFile;
        }
        fclose(f);
      } }
    // OFF BY DEFAULT, and the reason is measured:
    //
    // file A: without the block plays in HDR10; WITH the block engages Dolby
    // Vision.
    // several others: without the block play normally; WITH the block get NO
    // IMAGE
    // (one even showed the first frame and froze, with the
    // audio running).
    //
    // Gaining DV on one file and losing the image on several is a bad trade. And
    // there's no
    // way to choose automatically: I tried a deadline that would reload without
    // the block if the pipeline didn't report video, and it DOESN'T WORK — uMS
    // reports videoInfo (3840x1606, hdrType DolbyVision) and loadCompleted
    // normally even when no frame reaches the plane. "Reported" isn't
    // "displayed", and there's no advancing-frame signal in uMS: currentTime
    // moves with the audio.
    //
    // So it becomes OPT-IN, to experiment file by file:
    // echo "8 single" > /tmp/nuvio-dv.conf   (or "7 dual") rm /tmp/nuvio-dv.conf
    // back to safe The definitive path is knowing the file's real profile before
    // claiming
    // anything: read the MKV header via HTTP Range and find the
    // BlockAdditionMapping with dvcC/dvvC, which is where Matroska stores that.
    if (!profile || !*profile || !strcmp(profile, "off")) {
      /* no declaration: known and safe behaviour */
    } else {
      snprintf(dolby, sizeof dolby,
               "\"externalStreamingInfo\":{\"contents\":{\"DolbyHdrInfo\":{"
               "\"encryptionType\":\"clear\",\"profileId\":%s,\"trackType\":\"%s\"}}},",
               (profile && *profile) ? profile : "8",
               (track && *track) ? track : "single");
      printf("[video] DolbyHdrInfo declared: %s\n", dolby); fflush(stdout);
      dvInLoad = 1;
    }
  }
  // LG's player fetches by itself. When everything goes through Nord it gets an address of the
  // app's instead, and when there is none it gets nothing (our own player asks for `url`).
  if (!live_relay_way(url, cabsHttp, way, sizeof way)) {
    printf("[video] nothing to hand to the TV: everything goes through Nord, and this can't\n"); fflush(stdout);
    failed = 1;
    return 0;
  }
  { char hh[768];
    buildHttpHeader(hh, sizeof hh);
    // 1920x1080 is the most it takes when no size is named.
    char sharp[120] = "";
    if (isHls && hlsStart > 0) snprintf(sharp, sizeof sharp, "\"adaptiveStreaming\":{\"maxWidth\":3840,\"maxHeight\":2160,\"bps\":{\"start\":%lld}},", (long long)hlsStart * 1000);
  snprintf(load, sizeof load,
      "{\"payload\":{%s\"option\":{%s"
      "\"appId\":\"" NV_APP_ID "\","
      "%s%s%s"
      "\"windowId\":\"%s\"}},"
      "\"uri\":\"%s\",\"type\":\"media\"}",
      // BESIDE "option", not in it: LG's media server reads payload.mediaTransportType. What a
      // film needs to jump in its file means nothing to a channel, and LG's browser leaves it out.
      isHls ? "\"mediaTransportType\":\"HLS\"," : "", isHls ? sharp : "\"useSeekableRanges\":true,",
      dolby, hh, isHls ? "" : "\"bufferControl\":{\"userBufferCtrl\":false},",
      // On the ACB path the id is any marker (it just can't be empty, see
      // above); on webOS 5's it's the REAL address of the exported plane and a
      // wrong value here leaves the video with nowhere to go.
      expWin[0] ? expWin : "window_id_dummy",
      way);
    if (strlen(load) >= sizeof load - 1) {
      printf("[video] load payload didn't fit in %zu bytes (URL of %zu): refusing\n",
             sizeof load, strlen(url));
      fflush(stdout);
      failed = 1;
      return 0;
    } }
  { const char *host = strstr(url, "://");
    if (isPrivate) printf("[video] URL: a channel at %.*s%s\n", host ? (int)strcspn(host + 3, "/?#") : 0, host ? host + 3 : "", isHls ? ", as HLS" : "");
    else printf("[video] URL: %s\n", url);
    fflush(stdout); }
  msOfLoad = nowMs();
  if (video_before_load) video_before_load();
  if (filmTakes(url, load, mySession)) return 1;
  // One of ours may still be leaving: LG's player finds no decoder before that.
  if (!film_gone()) { snprintf(lgLoad, sizeof lgLoad, "%s", load); lgSession = mySession; return 1; }
  callCtx("load", load, toLoad, (void *)(uintptr_t)mySession);
  return 1;
}

void video_stop(void) {
  char b[128];
  // Also invalidates the session still waiting for the load's return. That was
  // the open -> leave -> open case that froze: there was no mediaId to unload,
  // but the old callback was still alive and contaminated the new one.
  session++;
  bindPending = 0;
  recovering = 0; recoverNoAdvance = 0; resumeEm = posToLoad = 0.0;
  audioToLoad = subToLoad = -1;
  subUrlToLoad[0] = 0;
  pauseRequested = 0; seekEm = 0; mkvPending = 0;
  heldNow = heldPlayed = 0;
  if (on && media[0]) {
    snprintf(b, sizeof b, "{\"mediaId\":\"%s\"}", media);
    call("unload", b, soLog);
  }
  filmEnds();
  media[0] = 0; is_playing = ready = 0; failed = 0; audioNotSup = 0; errorCode = 0;
  media_clock_sample(0,mediaNow(),0);
}

void video_pause(int paused) {
  char b[128];
  // OK while it still loads after a paused reload: video_pump lets it go.
  if (!paused) keepPaused = 0;
  if (!on || !media[0]) return;
  // A seek waiting for its rest goes out before "play", as at loadCompleted. The other
  // way round, the film played on from the old place until the rest was over.
  if (!paused && seekEm) { seekEm = 0; seekNow(seekTarget); }
  snprintf(b, sizeof b, "{\"mediaId\":\"%s\"}", media);
  call(paused ? "pause" : "play", b, soLog);
  media_clock_running(mediaNow(),!paused&&!bufferingSince);
  is_playing = !paused;
  pauseRequested = paused;
  // "play" can bring the pipeline back to 1x; send the chosen speed again.
  if (!paused) velSent = 1.0;
}


// Playback speed through uMS. audioOutput:true keeps the sound on at speeds
// other than 1x (the pipeline pitch-corrects; without it webOS mutes).
void video_speed(double rate) {
  if (!(rate >= 0.25 && rate <= 4.0)) rate = 1.0;
  speed = rate;
  media_clock_rate(mediaNow(), rate);
}
// Sent only once the pipeline is loaded AND playing: nothing shows that
// setPlayRate on a paused source won't resume it, and the pause is the viewer's.
static void velPump(void) {
  char b[160];
  if (!on || !media[0] || !ready || !is_playing || speed == velSent) return;
  velSent = speed;
  snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"playRate\":%.2f,\"audioOutput\":%s}",
           media, speed, volTarget == 0 ? "false" : "true");
  call("setPlayRate", b, soLog);
}
double video_speed_current(void) { return speed; }

// THE VOLUME IS REMEMBERED and sent again on loadCompleted and on the first
// `playing`. trailer.c asks for 0 as soon as the media id exists, which is
// before the pipeline loaded, and uMS dropped that setVolume: the muted
// trailer came out at full volume (Roro, 05/12/2026: "the trailers aren't
// muted"). -1 = nobody asked, the pipeline keeps its own volume.
//
// MUTE GOES TWO WAYS. setVolume alone still left the poster trailer audible on
// Roro's C4 (webOS 24, 06/12/2026), so a muted source also gets setPlayRate
// with audioOutput:false — the uMS switch that silences the audio output
// itself (com.webos.media docs) — once the pipeline is loaded. Unmuting sends
// audioOutput:true back. velPump follows the same flag.
static void volumeSend(void) {
  char b[160];
  if (volTarget < 0 || !on || !media[0]) return;
  // With "ease", the shape uMediaClient::setVolume itself sends (webOS
  // umediaserver); the bare form was what the C4 seemed to ignore.
  snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"volume\":%d,\"ease\":{\"duration\":0,\"type\":\"Linear\"}}",
           media, volTarget);
  call("setVolume", b, soLog);
  if (ready) {
    snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"playRate\":%.2f,\"audioOutput\":%s}",
             media, speed, volTarget > 0 ? "true" : "false");
    call("setPlayRate", b, soLog);
  }
  printf("[video] volume %d sent (%s)\n", volTarget, ready ? "volume + audio output" : "volume only, no load");
  fflush(stdout);
}
void video_volume(int pct) {
  if (pct < 0) pct = 0; else if (pct > 100) pct = 100;
  volTarget = pct;
  volumeSend();
}

// NOT USED BY THE TRAILER SINCE 1.5.96 (Roro: not the whole TV); kept so a
// TV muted by 1.5.95 is unmuted on launch (tvMuteRestore).
// THE TRAILER'S SEAMLESS MUTE = THE TV'S OWN MUTE (luna://com.webos.audio
// setMuted, LG's documented app API for muting). LG runs one media per app,
// so the sound cannot come from a second stream, and on Roro's C4 the
// stream's setVolume/audioOutput did not silence a trailer. The trailer that
// has sound keeps playing its "-play" playlist; muting it mutes the TV and
// unmuting brings the sound back, with no reload. The TV is unmuted whenever
// the trailer closes, a new source starts (the player), the app goes to the
// background or exits; a crash leaves NV_TV_MUTE_BRAND, and the next launch
// unmutes.
#define NV_TV_MUTE_BRAND "/tmp/nuvio-tv-mudo"
static int toMuteTv(LSHandle *h, LSMessage *m, void *u) {
  const char *p = lsPayload(m);
  (void)h;
  printf("[video] tv mute %d: %s\n", (int)(uintptr_t)u, p ? p : "(null)"); fflush(stdout);
  if (p && strstr(p, "\"returnValue\":false")) {
    tvMuteFailed = 1;
    if ((uintptr_t)u) { tvMuteSent = 0; remove(NV_TV_MUTE_BRAND); }
  }
  return 1;
}
static void tvMuteSend(int m) {
  char b[48];
  snprintf(b, sizeof b, "{\"muted\":%s}", m ? "true" : "false");
  callEm("com.webos.audio", "setMuted", b, toMuteTv);
  // callEm has no ctx: tell the reply which way it went through the log
  // line instead; a refusal is a refusal either way.
  tvMuteSent = m;
  if (m) { FILE *f = fopen(NV_TV_MUTE_BRAND, "w"); if (f) fclose(f); }
  else remove(NV_TV_MUTE_BRAND);
  printf("[video] tv mute -> %d\n", m); fflush(stdout);
}
static void tvMutePump(void) {
  if (!on || tvMuteFailed) return;
  if (tvMuteWants != tvMuteSent) tvMuteSend(tvMuteWants);
}
static void tvMuteRestore(void) {
  FILE *f = fopen(NV_TV_MUTE_BRAND, "r");
  if (!f) return;
  fclose(f);
  printf("[video] the previous session left the TV muted: unmuting\n");
  tvMuteSend(0);
}
void video_mute_tv(int m) {
  if (tvMuteFailed) return;
  tvMuteWants = m != 0;
  // Unmuting never waits for the next frame: nothing may leave the TV silent.
  if (!m && tvMuteSent && on) tvMuteSend(0);
}
int video_mute_tv_failed(void) { return tvMuteFailed; }

// THE LAST SOURCE FOR THE TRAILER BUTTON (Roro, 09/12: "automatic should look
// through multiple sources"). Apple and IMDb don't have every title; TMDB lists
// a YouTube trailer for nearly all of them, and the app can't play YouTube
// itself (no player for it on the LG). The TV's own YouTube app can: launched
// with contentTarget "v=<id>" it opens straight on that video, and Back
// returns here. com.webos.applicationManager/launch is a public method.
static char ytError[96], ytKey[40];
static void ytWatch(void);
// THE PUBLIC BUS (Roro's photo, 09/12: "app refused: Not permitted to send to
// com.webos.applicationManager"). The app's own LS2 handle may not call the
// app manager on this TV, but /usr/bin/luna-send-pub can reach the public
// bus from the jail: it is how the screensaver hold-off (screensaver.c) and the
// Homebrew Channel install (update.c) already talk, and Roro's log shows
// the tvpower answer coming back that way. applicationManager/launch is a
// public method there. The key was checked to be [A-Za-z0-9_-] only.
static void *launchYtPub(void *arg) {
  char cmd[400], line[300] = "", all[600] = "";
  FILE *f;
  (void)arg;
  snprintf(cmd, sizeof cmd,
           "/usr/bin/luna-send-pub -n 1 luna://com.webos.applicationManager/launch "
           "'{\"id\":\"youtube.leanback.v4\",\"params\":{\"contentTarget\":\"v=%s\"}}' 2>&1", ytKey);
  f = popen(cmd, "r");
  if (!f) { snprintf(ytError, sizeof ytError, "public bus unavailable"); return NULL; }
  while (fgets(line, sizeof line, f))
    if (strlen(all) + strlen(line) < sizeof all) strcat(all, line);
  pclose(f);
  printf("[video] youtube (public bus): %.300s\n", all); fflush(stdout);
  if (strstr(all, "\"returnValue\":true") || strstr(all, "\"returnValue\": true")) ytWatch();
  else {
    char t[80] = "";
    js_text(all, NULL, "errorText", t, sizeof t);
    snprintf(ytError, sizeof ytError, "%s", t[0] ? t : all[0] ? "launch refused" : "no answer");
  }
  return NULL;
}
// BACK TO THE APP AFTER YOUTUBE (Roro, 09/12: "clicking back did not go
// back to nuvio"). webOS has no "return to the caller" (LG on its developer
// forum, 01/2025: "Currently, no API is provided to return to the app"), and
// YouTube's Back leaves to the LG Home. So the app watches which app is in
// front (applicationManager/getForegroundAppInfo, subscribed, on the public
// bus) while YouTube plays, and the moment YouTube stops being the front app
// and something that isn't an app (the Home/launcher, or nothing) takes its
// place, it brings itself back. Another app opened from YouTube is left
// alone. Gives up after 3 hours or once Roroflix is in front again.
static volatile int ytWatchdogLive;
static int ehStartLg(const char *id) {
  return !id[0] || strstr(id, "com.webos.app.home") != NULL || strstr(id, "launcher") != NULL;
}
static void *watchYt(void *arg) {
  int fd[2];
  pid_t pid;
  FILE *f;
  char line[1024];
  int sawYt = 0;
  time_t until = time(NULL) + 3 * 3600;
  (void)arg;
  if (pipe(fd) != 0) { ytWatchdogLive = 0; return NULL; }
  pid = fork();
  if (pid == 0) {
    dup2(fd[1], 1); dup2(fd[1], 2); close(fd[0]); close(fd[1]);
    execl("/usr/bin/luna-send-pub", "luna-send-pub", "-i",
          "luna://com.webos.applicationManager/getForegroundAppInfo",
          "{\"subscribe\":true}", (char *)NULL);
    _exit(127);
  }
  close(fd[1]);
  if (pid < 0) { close(fd[0]); ytWatchdogLive = 0; return NULL; }
  f = fdopen(fd[0], "r");
  if (!f) { close(fd[0]); kill(pid, SIGTERM); waitpid(pid, NULL, 0); ytWatchdogLive = 0; return NULL; }
  printf("[video] youtube: watching the foreground app\n"); fflush(stdout);
  while (time(NULL) < until && fgets(line, sizeof line, f)) {
    char id[128] = "";
    if (!strstr(line, "appId")) continue;
    js_text(line, NULL, "appId", id, sizeof id);
    printf("[video] youtube: foreground = %s\n", id[0] ? id : "(none)"); fflush(stdout);
    if (!strcmp(id, NV_APP_ID)) { if (sawYt) break; else continue; }
    if (!strcmp(id, "youtube.leanback.v4")) { sawYt = 1; continue; }
    if (!sawYt) continue;
    if (ehStartLg(id)) {
      printf("[video] youtube left for %s: back to Roroflix\n", id[0] ? id : "(none)");
      fflush(stdout);
      system("/usr/bin/luna-send-pub -n 1 luna://com.webos.applicationManager/launch "
             "'{\"id\":\"" NV_APP_ID "\"}' >/dev/null 2>&1");
    }
    break;   // any other app: the person went somewhere on purpose
  }
  fclose(f);
  kill(pid, SIGTERM);
  waitpid(pid, NULL, 0);
  ytWatchdogLive = 0;
  return NULL;
}
static void ytWatch(void) {
  pthread_t t;
  if (ytWatchdogLive) return;
  ytWatchdogLive = 1;
  if (pthread_create(&t, NULL, watchYt, NULL) == 0) pthread_detach(t);
  else ytWatchdogLive = 0;
}
static int toLaunchYt(LSHandle *h, LSMessage *m, void *u) {
  const char *p = lsPayload(m);
  (void)h; (void)u;
  printf("[video] youtube: %.200s\n", p ? p : "(null)"); fflush(stdout);
  if (p && strstr(p, "\"returnValue\":true")) ytWatch();
  if (p && strstr(p, "\"returnValue\":false")) {
    if (strstr(p, "Not permitted")) {
      // Refused on our handle: the same launch through the public bus.
      pthread_t t;
      if (pthread_create(&t, NULL, launchYtPub, NULL) == 0) { pthread_detach(t); return 1; }
    }
    { char t[80] = "";
      js_text(p, NULL, "errorText", t, sizeof t);
      snprintf(ytError, sizeof ytError, "%s", t[0] ? t : "launch refused"); }
  }
  return 1;
}
const char *video_youtube_error(void) { return ytError; }
int video_open_youtube(const char *yt) {
  char load[256];
  int i;
  if (!on || !yt || !yt[0] || strlen(yt) > 32) return 0;
  for (i = 0; yt[i]; i++)
    if (!isalnum((unsigned char)yt[i]) && yt[i] != '-' && yt[i] != '_') return 0;
  snprintf(load, sizeof load,
           "{\"id\":\"youtube.leanback.v4\",\"params\":{\"contentTarget\":\"v=%s\"}}", yt);
  ytError[0] = 0;
  snprintf(ytKey, sizeof ytKey, "%s", yt);
  printf("[video] youtube: opening %s in the YouTube app\n", yt); fflush(stdout);
  callEm("com.webos.applicationManager", "launch", load, toLaunchYt);
  return 1;
}

// SEEK WITH REST.
//
// Measured on the TV: holding the arrow produced FOUR seeks in 0.8 s (16 s, 26
// s, 36 s, 46 s) — four range requests in a row to the same source, and ~71 s
// later the pipeline died. It isn't proven one causes the other, but sending
// four positions when the owner wanted ONE is wasteful anyway: the first three
// are discarded as soon as the fourth arrives.
//
// The DISPLAYED position changes at once (otherwise the bar doesn't respond to
// the press); what waits for the rest is the command to the pipeline.
#define SEEK_REST_MS 350

void video_fetch(double seconds) {
  if (!on || !media[0]) return;
  if (seconds < 0) seconds = 0;
  posSec = seconds;
  media_clock_seek(seconds,mediaNow());
  seekTarget = seconds;
  if (video_can_land()) { seekEm = 0; seekNow(seconds); return; }   // it has not begun yet
  seekEm = SDL_GetTicks() + SEEK_REST_MS;
}

// Actually sends. Called by video_pump when the rest expires.
static void seekNow(double seconds) {
  char b[192];
  if (!on || !media[0]) return;
  snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"position\":%d}",
           media, (int)(seconds * 1000.0));
  media_clock_seek_sent();
  call("seek", b, soLog);
  { char m[48]; snprintf(m, sizeof m, "seek para %ds", (int)seconds); milestone(m); }
}

// The hardware plane's rectangle. It's HERE that zoom modes happen:
// the video isn't an element with `transform: scale()` as in the web app — it's
// a plane behind the GL surface, and enlarging means sending a rectangle BIGGER
// than the screen, with negative x/y, and letting the excess go out the edge.
// It's the same result as the web's transform: the black bar embedded in the
// frame leaves the visible area instead of being (impossibly) cropped by
// object-fit.
//
// The rectangle CAN'T go past the screen. MEASURED: sending the ACB a rectangle
// with negative origin or larger than the panel (which was how I tried to
// enlarge) crops NOTHING — the plane simply GOES DARK, and the screen is black
// in every scaled mode, with an image only in ORIGINAL, the only one where the
// scale is 1. acbWindow receives ONE rectangle, the DESTINATION, and there's no
// source crop there; a hardware plane doesn't discard the excess as the browser
// compositor does with transform: scale(). What enlarges is video_window_source
// below, cropping the SOURCE.
void video_window(int x, int y, int w, int h) {
  long task = 0;
  int full = (x == 0 && y == 0 && w == 1920 && h == 1080);
  if (w < 1 || h < 1) return;
  if (x < 0) { w += x; x = 0; }
  if (y < 0) { h += y; y = 0; }
  if (x + w > 1920) w = 1920 - x;
  if (y + h > 1080) h = 1080 - y;
  if (w < 1 || h < 1) return;
  if (x == janX && y == janY && w == janW && h == janH) return;  // without repeating the same rect every frame
  janX = x; janY = y; janW = w; janH = h;
  // The simple window changes the plane without going through the
  // source/destination pair — the cache would stop reflecting what was applied
  // and swallow the next identical call (it was the "Blue restores the UI but
  // the video stays PiP-sized": the full-screen pair was equal to the last one
  // sent, and dedup discarded it).
  fonX = -1; dstX = -1;
  if (!on || !media[0]) return;   // with no media pinned, applying would be into the void
  if (!acb && !expWin[0]) return;
  printf("[video] window %d,%d %dx%d full=%d\n", x, y, w, h, full);
  fflush(stdout);
  if (expWin[0]) {
    // THE CRASH OF THE POSTER TRAILERS (Roro's 1.6.4 log, 09/12/2026). The
    // SDK header says src NULL = the whole frame, but this TV's SDL passes the
    // NULL straight to the compositor: "error marshalling arguments for
    // set_exported_window (signature oo): null value passed for arg 0" /
    // "Error marshalling request: Invalid argument". libwayland then marks the
    // display connection dead, the next frame fails and the app quits to the
    // LG home with no signal, so no crash report. It only bit when the uMS
    // answered the load before this call (a fast load, CH+, a quick reopen):
    // otherwise `midia` was still empty and the call returned above. The
    // whole frame is now said explicitly; video_window_source crops later.
    SDL_Rect src, dst;
    src.x = 0; src.y = 0; src.w = vidW > 0 ? vidW : 1920; src.h = vidH > 0 ? vidH : 1080;
    dst.x = x; dst.y = y; dst.w = w; dst.h = h;
    printf("[video] exported window (source %dx%d) -> %d\n", src.w, src.h, sdlExpWindow(expWin, &src, &dst));
    fflush(stdout);
    return;
  }
  acbWindowT(acb, x, y, w, h, full, &task);
}

const char *video_lend_window(void) {
  if (!video_start()) return NULL;
  video_stop();
  return expWin[0] ? expWin : NULL;
}
void video_lend_place(int w, int h) {
  SDL_Rect src, dst;   // never NULL, see video_window
  if (!expWin[0] || w < 1 || h < 1) return;
  src.x = src.y = dst.x = dst.y = 0; src.w = w; src.h = h; dst.w = 1920; dst.h = 1080;
  printf("[video] window lent (source %dx%d) -> %d\n", w, h, sdlExpWindow(expWin, &src, &dst));
  fflush(stdout);
  janX = janY = janW = janH = -1; fonX = dstX = -1;   // the next film places its own
}

// uMS's response to setDisplayWindow, LOGGED — and ACTED ON.
//
// The source/destination signature hasn't been confirmed on this TV yet
// (ls-monitor was left for later, the TV was busy). If it's wrong, the request
// is refused and the plane keeps the previous rectangle — that is, the symptom
// would again be "black screen on zoom", which is exactly the error this round
// fixed. So the refusal can't go silent: on the first returnValue:false the
// module GIVES UP on the uMS path and goes back to a full-screen acbWindow. The
// zoom is lost, which is a feature; the image isn't lost, which is the movie.
// Erring on the side of keeping video showing is the only defensible choice
// while this hasn't been measured.
static int noUms;   // 1 after uMS refused setDisplayWindow

static int toWindow(LSHandle *h, LSMessage *m, void *u) {
  const char *p = lsPayload(m);
  (void)h; (void)u;
  printf("[video] setDisplayWindow -> %s\n", p ? p : "(null)");
  fflush(stdout);
  if (p && strstr(p, "\"returnValue\":false")) {
    long task = 0;
    noUms = 1;
    printf("[video] uMS refused the source crop; back to fullscreen via ACB\n");
    fflush(stdout);
    janX = janY = 0; janW = 1920; janH = 1080;
    if (acb) acbWindowT(acb, 0, 0, 1920, 1080, 1, &task);
  }
  return 1;
}

// REAL ZOOM: crops the SOURCE and keeps the destination inside the screen.
//
// uMS accepts both rectangles in the same call — `source` in DECODED FRAME
// coordinates and `destination` in screen coordinates. So enlarging isn't
// inflating the destination (which darkens the plane), but asking for a SMALLER
// piece of the source
// for the same destination: that's how the black bar embedded in the frame
// leaves the visible area. It's the same image the web produces with transform:
// scale(), only computed on the right side of the scaler.
//
// Keeps acbWindow for the full-screen no-crop case, which already worked.
void video_crop_reapply(void) {
  long task = 0;
  if (fonX < 0 || !on || !media[0] || !acb || !acbWindowCustom) return;
  printf("[video] repeated crop: source %d,%d %dx%d -> dest %d,%d %dx%d -> %d\n",
         fonX, fonY, fonW, fonH, dstX, dstY, dstW, dstH,
         acbWindowCustomT(acb, fonX, fonY, fonW, fonH, dstX, dstY, dstW, dstH,
                         (dstX == 0 && dstY == 0 && dstW == 1920 && dstH == 1080), &task));
  fflush(stdout);
}

void video_window_source(int sx, int sy, int sw, int sh,
                        int dx, int dy, int dw, int dh) {
  char b[420];
  int full;
  if (sw < 2 || sh < 2 || dw < 1 || dh < 1) return;
  // uMS already refused once this session: don't insist. Each new attempt would
  // be another chance to leave the plane in a state without an image.
  if (noUms) { video_window(dx, dy, dw, dh); return; }
  // Destination pinned to the screen: the same limit that applies to acbWindow.
  if (dx < 0) { dw += dx; dx = 0; }
  if (dy < 0) { dh += dy; dy = 0; }
  if (dx + dw > 1920) dw = 1920 - dx;
  if (dy + dh > 1080) dh = 1080 - dy;
  if (dw < 1 || dh < 1) return;
  full = (dx == 0 && dy == 0 && dw == 1920 && dh == 1080);
  if (sx == fonX && sy == fonY && sw == fonW && sh == fonH &&
      dx == dstX && dy == dstY && dw == dstW && dh == dstH) return;
  fonX = sx; fonY = sy; fonW = sw; fonH = sh;
  dstX = dx; dstY = dy; dstW = dw; dstH = dh;
  janX = dx; janY = dy; janW = dw; janH = dh;   // o reaplicar do bind usa estes
  if (!on || !media[0]) return;
  // com.webos.service.tv.display's format: `sourceInput` is the crop in the
  // decoded frame, `displayOutput` the rectangle on screen, `sink` MAIN because
  // the video goes to the main plane (the secondary is PIP).
  snprintf(b, sizeof b,
           "{\"sink\":\"MAIN\",\"fullScreen\":%s,"
           "\"sourceInput\":{\"x\":%d,\"y\":%d,\"width\":%d,\"height\":%d},"
           "\"displayOutput\":{\"x\":%d,\"y\":%d,\"width\":%d,\"height\":%d}}",
           full ? "true" : "false", sx, sy, sw, sh, dx, dy, dw, dh);
  printf("[video] source %d,%d %dx%d -> dest %d,%d %dx%d\n",
         sx, sy, sw, sh, dx, dy, dw, dh);
  fflush(stdout);
  // webOS 5+: the crop lives in the exported window. `org` is the whole frame,
  // `src` the requested piece and `dst` the rectangle on screen — the same
  // three roles as tv.display's sourceInput/displayOutput, only told to SDL.
  if (expWin[0]) {
    SDL_Rect org, src, dst;
    org.x = 0;  org.y = 0;  org.w = vidW > 0 ? vidW : 1920; org.h = vidH > 0 ? vidH : 1080;
    src.x = sx; src.y = sy; src.w = sw; src.h = sh;
    dst.x = dx; dst.y = dy; dst.w = dw; dst.h = dh;
    if (sdlExpCrop && sdlExpCrop(expWin, &org, &src, &dst)) return;
    // Refused (or doesn't even exist): fall back to full screen without crop by
    // the same rule as the ACB — the zoom is lost, not the image.
    printf("[video] exported window refused the crop; no zoom\n"); fflush(stdout);
    noUms = 1;
    video_window(dx, dy, dw, dh);
    return;
  }
  // The path is the ACB, not direct luna: the hub refuses the app on
  // tv.display.
  if (acbWindowCustom && acb) {
    long task = 0;
    int r = acbWindowCustomT(acb, sx, sy, sw, sh, dx, dy, dw, dh, full, &task);
    printf("[video] acb custom window -> %d\n", r); fflush(stdout);
    if (r) return;
    printf("[video] acb refused the crop; back to fullscreen\n"); fflush(stdout);
  }
  noUms = 1;
  video_window(dx, dy, dw, dh);
  (void)b; (void)toWindow;
}

double video_pos(void)      { return media_clock_read(mediaNow()); }
int    video_seeking(void)  { return media_clock_seeking(); }
double video_duration(void)  { return durSec; }
double video_buffer_end(void) { return bufferSec; }
int    video_moves(void) { return moves; }
void   video_set_private(int yes) { privateAsk = yes; }
void   video_set_hls(int yes) { hlsAsk = yes; }
void   video_set_hls_start(int kbps) { hlsStartAsk = kbps; }
int    video_sized(void) { return sawVideo; }
int    video_playing(void)  { return is_playing; }
int    video_ready(void)   { return ready; }
int    video_can_land(void) { return filmOn && !ready && media[0] && film_state() == FILM_READY; }
int    video_own(void)     { return filmOn && ready; }
int    video_own_films(void)  { return settings_own_player() && film_can(); }
int    video_own_truehd(void) { return video_own_films() && film_truehd(); }
const char *video_own_left(void) { const int i = filmOn ? 0 : filmWas(urlCurrent); return i ? filmLeft[i - 1] : ""; }
int    video_audio_leaves(int i) { return filmOn && !film_audio_ours(i); }
// There's media loaded. The hole in the surface uses THIS and not
// loadCompleted:
// opening the hole early costs nothing (behind it there's only the video plane)
// and waiting for the event would leave the screen drawn over the video if the
// event changes name or doesn't come.
int    video_active(void)    { return media[0] != 0; }
// Real pipeline error on the current source ("Playing error" and the like).
// Reset on the next video_play. The channel watchdog uses this to change source
// — without the flag, a pipeline that loads and dies right after never fires
// the next in the list.
int    video_failed(void)   { return failed; }
int    video_audio_not_supported(void) { return audioNotSup; }
// NO SOUND AT ALL. errorCode 200 alone doesn't mean that: with TrueHD first in the file the
// TV reports it, leaves that track out and plays the next one.
int    video_silent(void) { return audioNotSup && ready && (nAudio < 1 || !audioHeard); }
int    video_finished(void) { return finished; }
unsigned video_buffering_ms(void) {
  Uint32 d = bufferingSince;
  if (!d) return 0;
  // 1 and not 0 when the stamp just came out: 0 is the answer reserved for "not
  // buffering", and returning it in the first millisecond would say the
  // opposite of what happened.
  { Uint32 v = SDL_GetTicks() - d; return v ? (unsigned)v : 1u; }
}

int  video_n_audio(void)   { return nAudio; }
int  video_n_subtitle(void) { return nSub; }
const VideoTrack *video_audio(int i)   { return (i >= 0 && i < nAudio) ? &trackAudio[i] : NULL; }
const VideoTrack *video_subtitle(int i) { return (i >= 0 && i < nSub) ? &trackSub[i] : NULL; }
int video_subtitle_ordinal_mkv(int i) { return (i >= 0 && i < nSub) ? trackSub[i].ordinalMkv : -1; }

// See video.h. Derived from the two signals that already exist, with no new
// state: the probe "came back" when it's neither pending nor running. Before
// sourceInfo both are 0 and this would say "came back" — but then nSub is also
// 0 and there's no track to choose, so nobody asks.
int video_mkv_probed(void) {
  if (!urlCurrent[0] || sourceMp4) return 2;
  return (mkvPending || threadMkvLive) ? 0 : 1;
}

// Fires the probe NOW, outside video_pump's buffer trigger. Called by the
// subtitles sheet (#92, webOS 25): the person picked a track and the ordinal
// only exists after the probe — waiting for 20 s of buffer that on a slow
// source never come left the ASS track with the TV silently, without a log line
// saying why. The 320 KB compete with the buffer (measured), but the mkvass
// harvest that comes next asks for more than that.
void video_probe_mkv_now(void) {
  if (!mkvPending || threadMkvLive || !urlCurrent[0]) return;
  mkvPending = 0;
  threadMkvLive = 1;
  printf("[mkv] header probe fired (buffer %.0f s ahead)\n", bufferSec - posSec);
  fflush(stdout);
  if (pthread_create(&threadMkv, NULL, readMkv, NULL) != 0) threadMkvLive = 0;
  else pthread_detach(threadMkv);
}
int  video_audio_current(void)   { return audioCurrent; }
int  video_subtitle_current(void) { return subCurrent; }
int  video_has_atmos(void)        { return saidAtmos; }
int  video_left_truehd(void)      { return fileTrueHD; }
// The BADGE now comes from the PIPELINE, not the source's claim.
//
// `vidDV` is what the addon CLAIMED about the URL, and it's still what the bind
// describes to tv.display (buildVideoData reads vidDV, not this function) —
// there the claim is the only info available before there's an image, and
// without it there's no way to ask for Dolby Vision. But for the BADGE it's the
// wrong source: it's MEASURED on this TV that an MKV announced as DV comes back
// with hdrType "HDR10" in videoInfo. Lighting the badge on the claim made the
// screen announce Dolby Vision over an HDR10 stream — and a badge that lies is
// worse than a missing badge, because it's what the owner trusts to know they
// got the good version.
//
// Before videoInfo arrives, vidHdr is "none" and the answer is 0: no badge for
// a few seconds is honest; a badge that appears and then contradicts itself
// isn't.
int  video_has_dolby_vision(void) {
  return !strcasecmp(vidHdr, "DolbyVision") || !strcasecmp(vidHdr, "dolby_vision");
}
// Raw pipeline hdrType, so the screen can say "HDR10" when it's HDR10 instead
// of staying silent. "none" when the stream is SDR or not yet known.
const char *video_hdr(void)       { return vidHdr; }
int  video_width(void)          { return vidW; }
int  video_height(void)           { return vidH; }
double video_fps_current(void)     { return vidRateReceived ? vidRate : 0; }

// See the "BLACK SCREEN WITH AUDIO PLAYING" block in video.h. Reuses the
// `recuperando` machinery, which already knows how to reload the source and go
// back to the position — reimplementing the reload here would be a second path
// for the same thing, and the load needs to happen on the main thread.
// webOS's tv.display has the sourceInput/displayOutput pair: asking for a
// SMALLER piece of the frame for the same destination is a real crop.
int  video_crop_source(void) { return 1; }

int  video_can_force_sdr(void) { return urlCurrent[0] != 0; }
void video_force_sdr(void) {
  if (!urlCurrent[0]) return;
  noDVForced = 1;
  if (recovering) return;            // a reload is already on the way
  recovering = 1;
  resumeEm = posSec;
  printf("[video] manual request: reload without HDR at %.1fs "
         "(pipeline hdr=%s, source claimed DV=%d)\n",
         posSec, vidHdr, dvRequest);
  fflush(stdout);
}

void video_set_dv(int dv) { dvRequest = dv ? 1 : 0; }

void video_choose_audio(int i) {
  char b[192];
  const VideoTrack *f = video_audio(i);
  if (!on || !media[0] || !f) return;
  snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"type\":\"audio\",\"index\":%d}",
           media, f->number);
  call("selectTrack", b, soLog);
  audioCurrent = i;
}

void video_choose_subtitle(int i) {
  char b[192];
  if (!on || !media[0]) return;
  if (i < 0) {
    snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"enable\":false}", media);
    call("setSubtitleEnable", b, soLog);
    subCurrent = -1;
    return;
  }
  { const VideoTrack *f = video_subtitle(i);
    if (!f) return;
    // Image track the TV does not know (PGS): the app draws it, so the TV's
    // own subtitles go off and nothing is sent to selectTrack.
    if (f->number < 0) {
      snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"enable\":false}", media);
      call("setSubtitleEnable", b, soLog);
      subCurrent = i;
      subUrlCurrent[0] = 0;
      return;
    }
    snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"enable\":true}", media);
    call("setSubtitleEnable", b, soLog);
    snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"type\":\"text\",\"index\":%d}",
             media, f->number);
    call("selectTrack", b, soLog);
    subCurrent = i;
    subUrlCurrent[0] = 0;   // went back to a track of the file
    applyStyle(); }
}

// The chosen style, saved because the PIPELINE IS BORN ON EACH LOAD and
// inherits nothing from the previous video. Reapplied at loadCompleted and
// whenever the subtitle is (re)selected.
static VideoSubtitleStyle style = { 100, 0, 0, 5, 2, 0, 0, 0 };
static int hasStyle;

static void applyStyle(void) {
  char b[256];
  if (!on || !media[0] || !hasStyle) return;
  /* Embedded still belongs to uMS: reduces the percentage to the five steps. */
  /* The TV's level 1 draws well above the app's 100 % (Roro found embedded
   * subtitles too large and the size row unable to shrink them): 100 % and
   * below is now the smallest level, each 25 % above it one level more. */
  { int p=style.size2, t=p<=100?0:p<=125?1:p<=150?2:p<=175?3:4;
    snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"fontSize\":%d}", media, t);
    call("setSubtitleFontSize", b, soLog); }
  { int c = style.color;
    if (c < 0 || c >= VIDEO_SUB_NCORES) c = 0;
    snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"charColor\":\"%s\"}",
             media, VIDEO_SUB_COLORS[c]);
    call("setSubtitleCharacterColor", b, soLog); }
  // Opacity OF THE LETTERS, separate from the background's. The handler exists
  // in the C9's firmware (`setSubtitleCharacterOpacity`) and takes 0..255.
  // Three levels avoid an endless sheet on the remote and keep the text
  // readable over video.
  { int op = style.opacity == 3 ? 64 : style.opacity == 2 ? 128
           : style.opacity == 1 ? 191 : 255;
    snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"charOpacity\":%d}", media, op);
    call("setSubtitleCharacterOpacity", b, soLog); }
  // The background is the color+opacity pair: without declaring the color,
  // changing only the opacity has nothing to reveal.
  { int f = style.bg; if (f < 0) f = 0; if (f > 4) f = 4;
    int op = f == 4 ? 255 : f * 64;
    snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"bgColor\":\"black\"}", media);
    call("setSubtitleBackgroundColor", b, soLog);
    snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"bgOpacity\":%d}", media, op);
    call("setSubtitleBackgroundOpacity", b, soLog); }
  // uMS has eight levels; Enhanced's -20..50 scale is approximated here.
  { int p = (style.pos2 + 25) / 10;
    if (p < 0) p = 0; if (p > 7) p = 7;
    snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"position\":%d}", media, p - 3);
    call("setSubtitlePosition", b, soLog); }
  // VERIFIED ON SCREEN: "uniform" draws an outline around the letters. "none"
  // is the borderless one. uMS's return isn't proof here — it answered
  // returnValue:true even for invented values.
  { const char *ed = style.border == 2 ? "dropShadow"
                   : (style.border == 1 ? "uniform" : "none");
    snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"charEdgeType\":\"%s\"}",
             media, ed);
    call("setSubtitleCharacterEdge", b, soLog); }
  // Send zero too: without this, setting the delay back to 0 left the last
  // non-zero value in uMS until the next playback.
  snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"sync\":%d}", media, style.delayMs);
  call("setSubtitleSync", b, soLog);
}

void video_subtitle_style(const VideoSubtitleStyle *e) {
  if (!e) return;
  style = *e;
  hasStyle = 1;
  applyStyle();
}

void video_set_mp4(int ehMp4) { sourceMp4 = ehMp4; }

void video_subtitle_external(const char *url) {
  char b[1400], recognizable[1024], way[1100];
  if (!on || !media[0] || !url || !*url) return;
  // uMS downloads and syncs by itself — the app only points. It's what allows
  // using an OpenSubtitles subtitle on a file that has none embedded. On this
  // LG, URI /file/123 produced errorCode 210 "Unknown Subtitle"; the SAME file
  // served as /file/123.srt is recognized by the format.
  video_normalize_url_subtitle(url, recognizable, sizeof recognizable);
  if (!live_relay_way(recognizable, "", way, sizeof way)) return;
  snprintf(b, sizeof b,
           "{\"mediaId\":\"%s\",\"uri\":\"%s\",\"preferredEncodings\":[\"UTF-8\"]}",
           media, way);
  call("setSubtitleSource", b, soLog);
  snprintf(subUrlCurrent, sizeof subUrlCurrent, "%s", recognizable);
  snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"enable\":true}", media);
  call("setSubtitleEnable", b, soLog);
  applyStyle();
  printf("[video] external subtitle: %.80s\n", recognizable);
  fflush(stdout);
}

void video_end(void) {
  if (!on) return;
  video_stop();
  // The TV's sound service is told goodbye by the film's own thread.
  for (int i = 0; i < 120 && !film_gone(); i++) wait_(10);
  if (tvMuteSent) video_mute_tv(0);
  if (acb) { acbDestroyT(acb); acb = 0; }
  if (expWin[0] && sdlExpDestroy) { sdlExpDestroy(expWin); expWin[0] = 0; }
  if (loop) loopStop(loop);
  if (bus && lsUnregister) {
    errorClear();
    lsUnregister(bus, ERROR);
    errorClear();
    bus = NULL;
  }
  on = 0;
}
// uMS draws the embedded subtitle by itself: nothing for the app to paint.
int video_subtitle_native(char *d, int t) { (void)t; if (d) d[0] = 0; return 0; }

#endif

#endif  /* webOS ou Mac; Android tem video_android.c */
