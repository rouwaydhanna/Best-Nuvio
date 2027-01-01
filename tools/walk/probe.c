// The remote control and the measuring tape of tools/walk: linked into the
// walk's Linux build only (NV_PROBE=1 in tools/build-linux.sh), never into the
// app that ships. It sits on SDL's own calls with the linker's --wrap, so the
// app's code is exactly the shipped one:
//
//   SDL_GL_SwapWindow   once per frame, on the UI thread: answers the walk
//   SDL_GetTicks & co.  a clock that can run NV_PROBE_SPEED times faster
//   glDrawArrays        skipped while nobody looks (NV_PROBE_BLIND=1), on the screen itself
//   glUniform*          hashed: two equal frames in a row = nothing moves
//
// With NV_PROBE_TIMING=1 GL does nothing at all, so the CPU time of a frame is
// the app's own (Mesa's software drawing would drown it), and a sampler notes
// where the UI thread was every 2 ms: the worst frame comes with its stacks.
//
// With NV_PROBE_FILM=FILE the clock moves exactly 1/60 s per frame, however long
// the frame took, and every frame goes to FILE: what was drawn, where, how
// opaque and by which functions, plus a small picture. tools/walk/motion.py
// reads it and finds what jumps, blinks or stutters.
//
// It listens on the unix socket NV_PROBE_SOCK, one text command per line, one
// JSON (or "ok") line back:
//   key NAME [holdMs]   a press of the remote, with the TV's own scancodes
//   text WORDS          typed text (search fields)
//   phone               the address of the page for a phone (src/phone_link.c)
//   window hidden       another app is in front (window shown: this one again)
//   break               the video dies in the middle
//   state               where the app is, what is open, the worst frame since
//   settle MAXMS        answers when two frames look the same (or after MAXMS)
//   wait MS             answers MS of app time later
//   shot PATH           raw RGB of the next frame, as PATH (PPM)
#define _GNU_SOURCE
#include <SDL2/SDL.h>
#include <SDL2/SDL_opengles2.h>
#include <errno.h>
#include <execinfo.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>
#include "app.h"
#include "layout.h"
#include "tracks.h"
#include "video.h"
#include "video_mac.h"
#include "session.h"
#include "profiles.h"
#include "catalog.h"

extern Screen_ nv_app_screen;   // app.c's static `screen`, renamed by objcopy
void tex_stats(int *items, int *pending, long *bytes, int *hot, long *bytesHot);
const char *detail_imdb(void) __attribute__((weak));
const char *detail_season_line(void) __attribute__((weak));
const char *live_tv_says(void) __attribute__((weak));
int live_tv_busy(void) __attribute__((weak));
int detail_index(void) __attribute__((weak));
const char *phone_link_address(void) __attribute__((weak));
int player_mini_active(void);
int player_controls_visible(void);
float player_pos_sec(void);
int video_active(void);
int trailer_is_open(void);
#include "probe_open.inc"        // every `int X_is_open(void)` found in src/*.h

static double speed = 1.0;
static int blind, timing, fdListen = -1, fdC = -1;
static FILE *film;                       // NV_PROBE_FILM
static int hitch;                        // NV_PROBE_HITCH: ms that one frame in 45 takes in the film
static volatile Uint64 filmTime;         // app time in microseconds, by the frame
#define FILM_STEP 16667
static Uint64 perfZero;
static double perfFreq;

// ---------------------------------------------------------------- the clock
Uint64 __real_SDL_GetPerformanceCounter(void);
Uint64 __real_SDL_GetTicks64(void);
void   __real_SDL_Delay(Uint32 ms);
int    __real_addons_profile_da_list(void);
__attribute__((constructor)) static void clockStart(void) {
  const char *s = getenv("NV_PROBE_SPEED");
  if (s && atof(s) > 0) speed = atof(s);
  timing = getenv("NV_PROBE_TIMING") && atoi(getenv("NV_PROBE_TIMING"));
  blind = getenv("NV_PROBE_BLIND") && atoi(getenv("NV_PROBE_BLIND"));
  perfZero = __real_SDL_GetPerformanceCounter();
  if (getenv("NV_PROBE_FILM")) { film = fopen(getenv("NV_PROBE_FILM"), "wb"); filmTime = 50000; }
  if (getenv("NV_PROBE_HITCH")) hitch = atoi(getenv("NV_PROBE_HITCH"));
}
Uint64 __wrap_SDL_GetPerformanceCounter(void) {
  if (film) return perfZero + (Uint64)((double)filmTime * 1e-6 * (double)SDL_GetPerformanceFrequency());
  Uint64 now = __real_SDL_GetPerformanceCounter();
  return perfZero + (Uint64)((double)(now - perfZero) * speed);
}
Uint64 __wrap_SDL_GetTicks64(void) { if (film) return filmTime / 1000; return (Uint64)((double)__real_SDL_GetTicks64() * speed); }
Uint32 __wrap_SDL_GetTicks(void) { return (Uint32)__wrap_SDL_GetTicks64(); }
// NV_PROBE_ACCOUNT: the add-ons count as the account's own, as on the TV. Only then does
// Continue Watching look up what a show is called and which episode comes next.
int __wrap_addons_profile_da_list(void) {
  static int account = -1;
  if (account < 0) account = getenv("NV_PROBE_ACCOUNT") != NULL;
  return account ? 1 : __real_addons_profile_da_list();
}
void __wrap_SDL_Delay(Uint32 ms) { __real_SDL_Delay((Uint32)(ms / speed + 0.5)); }

// --------------------------------------------------------------- the picture
static Uint64 hashNow = 1469598103934665603ull, hashBefore, hashOlder;
static int nDraws, lastDraws, seeing = 4;   // frames still drawn for real
static void mix(const void *p, size_t n) {
  const unsigned char *b = p;
  while (n--) hashNow = (hashNow ^ *b++) * 1099511628211ull;
}

// The photograph the app takes of a screen it leaves is as big as the TV. In a
// small window that is another picture than the screen itself, a little sharper
// here and softer there, and every fade would begin with a cut.
int __real_gfx_snap_start(int w, int h);
int __wrap_gfx_snap_start(int w, int h) {
  GLint v[4];
  if (film) { glGetIntegerv(GL_VIEWPORT, v); if (v[2] > 0 && v[3] > 0) { w = v[2]; h = v[3]; } }
  return __real_gfx_snap_start(w, h);
}

// The film: one record per thing drawn on the screen itself (what goes into a
// texture first is seen when that texture is drawn).
typedef struct { Uint32 who, tex; float r[4], c[4]; short clip[4]; Uint16 mode, u4; } Drawn;
static Drawn drawn[4096];
static int nDrawn, nU4;
static float firstU4[4], lastU4[4];
static GLuint texNow, progNow; static GLint fboNow, scis[4], vp[4]; static int scissor;
extern char __executable_start, etext;
static Uint32 whoDraws(void **fp) {   // the chain of callers, by frame pointers
  static Uint32 known[8192]; Uint32 pc[10]; int n = 0; Uint32 h = 2166136261u;
  while (n < 10 && fp) {
    char *ret = fp[1]; void **up1 = fp[0];
    if (ret < &__executable_start || ret > &etext) break;
    pc[n] = (Uint32)(ret - &__executable_start); h = (h ^ pc[n]) * 16777619u; n++;
    if (up1 <= fp || (char *)up1 - (char *)fp > 1 << 20) break;
    fp = up1;
  }
  Uint32 at = h & 8191;
  while (known[at] && known[at] != h) at = (at + 1) & 8191;
  if (!known[at]) { known[at] = h; Uint32 head[3] = { 'C', h, (Uint32)n }; fwrite(head, 4, 3, film); fwrite(pc, 4, (size_t)n, film); }
  return h;
}
static int hasTexture(void) {   // a flat colour leaves whatever was bound before
  static signed char yes[1024];
  if (progNow >= 1024) return 1;
  if (!yes[progNow]) yes[progNow] = glGetUniformLocation(progNow, "uTex") >= 0 ? 1 : -1;
  return yes[progNow] > 0;
}
static void noteDraw(void **fp) {
  if (fboNow || nDrawn >= 4096) { nU4 = 0; return; }
  Drawn *d = &drawn[nDrawn++];
  d->who = whoDraws(fp); d->tex = hasTexture() ? texNow : 0; d->mode = (Uint16)progNow; d->u4 = (Uint16)nU4;
  memcpy(d->r, firstU4, sizeof d->r); memcpy(d->c, lastU4, sizeof d->c);
  if (nU4 < 2) d->c[3] = 1;
  float ex = vp[2] ? 1920.0f / vp[2] : 1, ey = vp[3] ? 1080.0f / vp[3] : 1;
  if (scissor) { d->clip[0] = (short)(scis[0] * ex); d->clip[1] = (short)((vp[3] - scis[1] - scis[3]) * ey);
                 d->clip[2] = (short)(scis[2] * ex); d->clip[3] = (short)(scis[3] * ey); }
  else { d->clip[0] = d->clip[1] = 0; d->clip[2] = 1920; d->clip[3] = 1080; }
  nU4 = 0;
}
void __real_glDrawArrays(GLenum m, GLint f, GLsizei n);
void __wrap_glDrawArrays(GLenum m, GLint f, GLsizei n) {
  if (film) noteDraw(__builtin_frame_address(0));
  nDraws++; mix(&n, sizeof n);
  // Into a texture always: a photograph of the screen is shown for many frames.
  if (!blind || seeing > 0 || fboNow) __real_glDrawArrays(m, f, n);
}
#define U(name, decl, call, ...) \
  void __real_##name decl; \
  void __wrap_##name decl { float v[] = { __VA_ARGS__ }; mix(&l, sizeof l); mix(v, sizeof v); if (!timing) __real_##name call; }
U(glUniform1f, (GLint l, float a), (l, a), a)
U(glUniform2f, (GLint l, float a, float b), (l, a, b), a, b)
U(glUniform3f, (GLint l, float a, float b, float c), (l, a, b, c), a, b, c)
void __real_glUniform4f(GLint l, float a, float b, float c, float d);
void __wrap_glUniform4f(GLint l, float a, float b, float c, float d) {
  float v[] = { a, b, c, d };
  mix(&l, sizeof l); mix(v, sizeof v);
  if (!nU4++) memcpy(firstU4, v, sizeof v);
  memcpy(lastU4, v, sizeof v);
  if (!timing) __real_glUniform4f(l, a, b, c, d);
}
void __real_glBindTexture(GLenum t, GLuint id);
void __wrap_glBindTexture(GLenum t, GLuint id) { texNow = id; mix(&id, sizeof id); if (!timing) __real_glBindTexture(t, id); }
#define V(name, decl, call) \
  void __real_##name decl; \
  void __wrap_##name decl { if (!timing) __real_##name call; }
V(glClear, (GLbitfield m), (m))
V(glTexImage2D, (GLenum t, GLint l, GLint i, GLsizei w, GLsizei h, GLint b, GLenum f, GLenum y, const void *p), (t, l, i, w, h, b, f, y, p))
V(glTexSubImage2D, (GLenum t, GLint l, GLint x, GLint yy, GLsizei w, GLsizei h, GLenum f, GLenum y, const void *p), (t, l, x, yy, w, h, f, y, p))
V(glCopyTexSubImage2D, (GLenum t, GLint l, GLint x, GLint yy, GLint sx, GLint sy, GLsizei w, GLsizei h), (t, l, x, yy, sx, sy, w, h))
V(glGenerateMipmap, (GLenum t), (t))
void __real_glUseProgram(GLuint p);
void __wrap_glUseProgram(GLuint p) { progNow = p; if (!timing) __real_glUseProgram(p); }
void __real_glScissor(GLint x, GLint y, GLsizei w, GLsizei h);
void __wrap_glScissor(GLint x, GLint y, GLsizei w, GLsizei h) {
  scis[0] = x; scis[1] = y; scis[2] = w; scis[3] = h; __real_glScissor(x, y, w, h);
}
void __real_glEnable(GLenum c);
void __wrap_glEnable(GLenum c) { if (c == GL_SCISSOR_TEST) scissor = 1; __real_glEnable(c); }
void __real_glDisable(GLenum c);
void __wrap_glDisable(GLenum c) { if (c == GL_SCISSOR_TEST) scissor = 0; __real_glDisable(c); }
void __real_glBindFramebuffer(GLenum t, GLuint f);
void __wrap_glBindFramebuffer(GLenum t, GLuint f) { fboNow = (GLint)f; __real_glBindFramebuffer(t, f); }
void __real_glViewport(GLint x, GLint y, GLsizei w, GLsizei h);
void __wrap_glViewport(GLint x, GLint y, GLsizei w, GLsizei h) {
  if (!fboNow) { vp[0] = x; vp[1] = y; vp[2] = w; vp[3] = h; }
  __real_glViewport(x, y, w, h);
}

// --------------------------------------------------------------- the remote
static const struct { const char *name; int scan; SDL_Keycode sym; } KEYS[] = {
  {"Up", SDL_SCANCODE_UP, SDLK_UP}, {"Down", SDL_SCANCODE_DOWN, SDLK_DOWN},
  {"Left", SDL_SCANCODE_LEFT, SDLK_LEFT}, {"Right", SDL_SCANCODE_RIGHT, SDLK_RIGHT},
  {"OK", SDL_SCANCODE_RETURN, SDLK_RETURN}, {"Back", NV_SCANCODE_BACK, 0},
  {"Red", NV_SCANCODE_RED, 0}, {"Green", NV_SCANCODE_GREEN, 0},
  {"Yellow", NV_SCANCODE_YELLOW, 0}, {"Blue", NV_SCANCODE_BLUE, 0}, {"Exit", NV_SCANCODE_EXIT, 0},
  {"ChUp", NV_SCANCODE_CH_UP, 0}, {"ChDown", NV_SCANCODE_CH_DOWN, 0},
  {"Play", SDL_SCANCODE_AUDIOPLAY, SDLK_AUDIOPLAY}, {"Pause", SDL_SCANCODE_PAUSE, SDLK_PAUSE},
  {"0", SDL_SCANCODE_0, SDLK_0}, {"1", SDL_SCANCODE_1, SDLK_1}, {"5", SDL_SCANCODE_5, SDLK_5}, {"2", SDL_SCANCODE_2, SDLK_2},
};
static struct { Uint32 at, rep; SDL_Event e; } up;   // the release still owed
static int press(const char *name, int hold) {
  for (size_t i = 0; i < sizeof KEYS / sizeof *KEYS; i++) {
    if (strcmp(KEYS[i].name, name)) continue;
    if (up.at) { SDL_PushEvent(&up.e); up.at = 0; }
    SDL_Event e; SDL_zero(e);
    e.type = SDL_KEYDOWN; e.key.state = SDL_PRESSED;
    e.key.keysym.scancode = (SDL_Scancode)KEYS[i].scan; e.key.keysym.sym = KEYS[i].sym;
    SDL_PushEvent(&e);
    e.type = SDL_KEYUP; e.key.state = SDL_RELEASED;
    up.e = e; up.at = SDL_GetTicks() + (hold > 0 ? hold : 70); up.rep = SDL_GetTicks() + 500;
    return 1;
  }
  return 0;
}

// ------------------------------------------------- where a slow frame was
extern char __executable_start;
#define SAMPLES 96
#define DEPTH 14
static struct { int n; void *pc[SAMPLES][DEPTH]; unsigned char d[SAMPLES]; } nowIn, worstIn;
static void sample(int sig) {
  (void)sig; int e = errno, i = nowIn.n;
  if (i < SAMPLES) { nowIn.d[i] = (unsigned char)backtrace(nowIn.pc[i], DEPTH); nowIn.n = i + 1; }
  errno = e;
}
static void samplerStart(void) {
  void *warm[2]; backtrace(warm, 2);   // the first call allocates: not in a signal
  struct sigaction sa; memset(&sa, 0, sizeof sa); sa.sa_handler = sample; sa.sa_flags = SA_RESTART;
  sigaction(SIGPROF, &sa, NULL);
  struct sigevent ev; memset(&ev, 0, sizeof ev);
  ev.sigev_notify = SIGEV_THREAD_ID; ev.sigev_signo = SIGPROF; ev._sigev_un._tid = (int)syscall(SYS_gettid);
  timer_t t; struct itimerspec it = { {0, 2000000}, {0, 2000000} };
  if (!timer_create(CLOCK_THREAD_CPUTIME_ID, &ev, &t)) timer_settime(t, 0, &it, NULL);
}

// -------------------------------------------------------------- the answers
static const char *SCREENS[] = { "login", "profiles", "home", "explore", "guide", "search", "library",
  "profile", "settings", "diagnostics", "player", "social", "addons", "schedule", "discover", "find", "yours", "live" };
static double cpuNow(void) {
  struct timespec t; clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
  return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}
static double wallNow(void) { return (double)__real_SDL_GetPerformanceCounter() * 1e3 / perfFreq; }
static double cpu0, wall0, worstCpu, worstCpuWall, worstWall;
static long nFrames, nFramesSince;

static void say(const char *s) {
  size_t n = strlen(s);
  while (n) {
    ssize_t k = send(fdC, s, n, MSG_NOSIGNAL);
    if (k < 0 && (errno == EAGAIN || errno == EINTR)) { usleep(200); continue; }
    if (k <= 0) { close(fdC); fdC = -1; return; }
    s += k; n -= (size_t)k;
  }
}
static void sayState(void) {
  static char b[65536], sub[72] = ""; int n, items, pend, hot, first = 1; long bytes, bytesHot, pages = 0, res = 0;
  FILE *f = fopen("/proc/self/statm", "r");
  if (f) { if (fscanf(f, "%ld %ld", &pages, &res) != 2) res = 0; fclose(f); }
  const VideoTrack *au = video_active() ? video_audio(video_audio_current()) : NULL;
  if (video_active()) tracks_sub_name(sub, sizeof sub); else sub[0] = 0;
  for (char *c = sub; *c; c++) if (*c == '"' || *c == '\\') *c = ' ';
  tex_stats(&items, &pend, &bytes, &hot, &bytesHot);
  const CatItem *page = detail_imdb && detail_index && detail_imdb()[0] ? cat_item(detail_index()) : NULL;
  int runs = 0, episodes = page ? cat_n_episodes(detail_index()) : 0;
  for (int i = 0; i < episodes; i++) runs += cat_minutes(cat_episode(detail_index(), i)->duration) > 0;
  n = snprintf(b, sizeof b, "{\"screen\":\"%s\",\"open\":[",
               (size_t)nv_app_screen < sizeof SCREENS / sizeof *SCREENS ? SCREENS[nv_app_screen] : "?");
  for (int i = 0; OPEN[i].name; i++)
    if (OPEN[i].fn()) { n += snprintf(b + n, sizeof b - (size_t)n, "%s\"%s\"", first ? "" : ",", OPEN[i].name); first = 0; }
  n += snprintf(b + n, sizeof b - (size_t)n,
    "],\"title\":\"%s\",\"live\":\"%s\",\"audio\":\"%s\",\"sub\":\"%s\",\"corner\":%d,\"controls\":%d,\"video\":%d,\"pos\":%.1f,\"playing\":%d,\"watched\":%d,\"saved\":%d,\"left\":%d,\"season\":\"%s\",\"runs\":\"%d/%d\",\"pending\":%d,\"texMB\":%.1f,\"rssMB\":%.0f,"
    "\"frames\":%ld,\"draws\":%d,\"cpu\":%.1f,\"cpuWall\":%.1f,\"wall\":%.1f,\"ms\":%u,\"stacks\":[",
    detail_imdb ? detail_imdb() : "", live_tv_says ? live_tv_says() : "", au ? au->lang : "", sub, player_mini_active(), player_is_open() && player_controls_visible(), video_active(), player_pos_sec(), video_playing(), page && cat_item_watched(page), page && page->inList, page ? page->remainingMin : 0, page && detail_season_line ? detail_season_line() : "", runs, episodes, pend,
    bytes / 1048576.0, res * 4096.0 / 1048576.0, nFramesSince, lastDraws, worstCpu, worstCpuWall, worstWall,
    SDL_GetTicks());
  if (worstCpu > 4)
    for (int i = 0; i < worstIn.n; i++) {
      n += snprintf(b + n, sizeof b - (size_t)n, "%s[", i ? "," : "");
      for (int d = 0; d < worstIn.d[i]; d++)
        n += snprintf(b + n, sizeof b - (size_t)n, "%s%lu", d ? "," : "", (unsigned long)((char *)worstIn.pc[i][d] - (char *)&__executable_start));
      n += snprintf(b + n, sizeof b - (size_t)n, "]");
    }
  worstIn.n = 0;
  snprintf(b + n, sizeof b - (size_t)n, "]}\n");
  worstCpu = worstCpuWall = worstWall = 0; nFramesSince = 0;
  say(b);
}

static struct { char kind; Uint32 at, start; int same; char path[512]; int countdown; } job;

static void shot(void) {
  GLint v[4]; glGetIntegerv(GL_VIEWPORT, v);
  int w = v[2], h = v[3];
  unsigned char *px = malloc((size_t)w * h * 4), *row = malloc((size_t)w * 3);
  FILE *f = fopen(job.path, "wb");
  if (px && row && f) {
    glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px);
    fprintf(f, "P6\n%d %d\n255\n", w, h);
    for (int y = h - 1; y >= 0; y--) {
      const unsigned char *s = px + (size_t)y * w * 4;
      for (int x = 0; x < w; x++) memcpy(row + x * 3, s + x * 4, 3);
      fwrite(row, 3, (size_t)w, f);
    }
  }
  if (f) fclose(f);
  free(px); free(row);
}

// One frame of the film: 'F', its number, keys pressed so far, how many things,
// picture or not; then the things; then the picture (RGB, half the window's width).
static int nKeys;
static void filmFrame(int moved) {
  static unsigned char *px, *small; static Uint32 number;
  enum { K = 2 }; int w = vp[2], h = vp[3], sw = w / K, sh = h / K;
  if (!px) { px = malloc((size_t)w * h * 4); small = malloc((size_t)sw * sh * 3); }
  Uint32 head[7] = { 'F', number++, (Uint32)nKeys, (Uint32)nDrawn, (Uint32)moved, (Uint32)sw, (Uint32)sh };
  fwrite(head, 4, 7, film); fwrite(drawn, sizeof *drawn, (size_t)nDrawn, film);
  if (moved) {
    glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px);
    for (int y = 0; y < sh; y++)
      for (int x = 0; x < sw; x++) {
        const unsigned char *s = px + ((size_t)(h - 1 - y * K) * w + x * K) * 4;
        for (int k = 0; k < 3; k++) {
          int sum = 0;
          for (int j = 0; j < K; j++) for (int i = 0; i < K; i++) sum += s[(i - j * w) * 4 + k];
          small[(y * sw + x) * 3 + k] = (unsigned char)(sum / (K * K));
        }
      }
    fwrite(small, 3, (size_t)sw * sh, film);
  }
}

static void command(char *l) {
  char *arg = strchr(l, ' ');
  if (arg) *arg++ = 0; else arg = l + strlen(l);
  if (!strcmp(l, "key")) {
    int hold = 0; char *h = strchr(arg, ' ');
    if (h) { *h++ = 0; hold = atoi(h); }
    nKeys++;
    say(press(arg, hold) ? "ok\n" : "?\n");
  } else if (!strcmp(l, "text")) {
    SDL_Event e; SDL_zero(e); e.type = SDL_TEXTINPUT;
    snprintf(e.text.text, sizeof e.text.text, "%s", arg);
    SDL_PushEvent(&e); say("ok\n");
  } else if (!strcmp(l, "break")) {
    mac_video_break(); say("ok\n");
  } else if (!strcmp(l, "close")) {   // the TV closes the app and lets it say goodbye
    SDL_Event e; SDL_zero(e); e.type = SDL_QUIT; SDL_PushEvent(&e); say("ok\n");
  } else if (!strcmp(l, "window")) {   // another app comes to the front, and leaves again
    int away = !strcmp(arg, "hidden");
    const Uint8 what[2] = { away ? SDL_WINDOWEVENT_FOCUS_LOST : SDL_WINDOWEVENT_SHOWN,
                            away ? SDL_WINDOWEVENT_HIDDEN : SDL_WINDOWEVENT_FOCUS_GAINED };
    for (int i = 0; i < 2; i++) {
      SDL_Event e; SDL_zero(e); e.type = SDL_WINDOWEVENT; e.window.event = what[i];
      SDL_PushEvent(&e);
    }
    say("ok\n");
  } else if (!strcmp(l, "sign-in")) {   // the walk put a session in the folder, as the server's answer would
    session_start(); profiles_load_active(); say("ok\n");
  } else if (!strcmp(l, "phone")) { say(phone_link_address ? phone_link_address() : ""); say("\n"); }
  else if (!strcmp(l, "state")) sayState();
  else if (!strcmp(l, "settle") || !strcmp(l, "wait")) {
    job.kind = l[0] == 's' ? 's' : 'w'; job.same = 0;
    job.start = SDL_GetTicks(); job.at = job.start + (Uint32)atoi(arg);
  } else if (!strcmp(l, "shot")) {
    job.kind = 'p'; snprintf(job.path, sizeof job.path, "%s", arg);
    job.countdown = blind ? 4 : 1; seeing = job.countdown + 1;
  } else if (!strcmp(l, "oops")) {   // walk.py --selftest: does the walk notice?
    volatile char *p = malloc(8); int i = atoi(arg);
    if (i == 1) { volatile char *q = p; free((void *)(p + 0)); say(q[1] ? "ok\n" : "ok \n"); }
    else if (i == 2) { say("ok\n"); for (;;) usleep(100000); }
    else if (i == 3) _exit(0);
    else { p = NULL; *p = 1; }
  } else say("?\n");
}

static void serve(void) {
  static char buf[1024]; static size_t used;
  if (fdListen < 0) {
    const char *path = getenv("NV_PROBE_SOCK");
    if (!path) return;
    struct sockaddr_un a = { .sun_family = AF_UNIX };
    snprintf(a.sun_path, sizeof a.sun_path, "%s", path); unlink(path);
    fdListen = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    if (bind(fdListen, (struct sockaddr *)&a, sizeof a) || listen(fdListen, 1)) perror("probe");
  }
  if (fdC < 0) {
    fdC = accept4(fdListen, NULL, NULL, SOCK_NONBLOCK | SOCK_CLOEXEC); used = 0; job.kind = 0;
    if (fdC < 0) return;
  }
  // One command at a time: the next line waits until this one was answered.
  while (!job.kind && fdC >= 0) {
    char *nl = memchr(buf, '\n', used);
    if (!nl) {
      ssize_t k = recv(fdC, buf + used, sizeof buf - used, 0);
      if (k == 0 || used == sizeof buf) { close(fdC); fdC = -1; }
      if (k <= 0) return;
      used += (size_t)k; continue;
    }
    *nl = 0; size_t n = (size_t)(nl - buf) + 1; char line[1024];
    memcpy(line, buf, n); memmove(buf, buf + n, used - n); used -= n;
    command(line);
  }
}

void __real_SDL_GL_SwapWindow(SDL_Window *w);
void __wrap_SDL_GL_SwapWindow(SDL_Window *w) {
  double c, wl;
  if (!perfFreq) perfFreq = (double)SDL_GetPerformanceFrequency();
  c = cpuNow() - cpu0; wl = wallNow() - wall0;
  if (nFrames > 0) {
    if (c > worstCpu) { worstCpu = c; worstCpuWall = wl; if (timing) worstIn = nowIn; }
    if (wl > worstWall) worstWall = wl;
  }
  if (timing && !nFrames) samplerStart();
  nFrames++; nFramesSince++;
  lastDraws = nDraws; nDraws = 0;
  if (film) { filmFrame(hashNow != hashBefore || nFrames < 3); nDrawn = 0; filmTime += hitch && nFrames % 45 == 44 ? (Uint64)hitch * 1000 : FILM_STEP; }
  if (job.kind == 'p' && --job.countdown <= 0) { shot(); job.kind = 0; say("ok\n"); }
  if (!blind || seeing > 0) __real_SDL_GL_SwapWindow(w);
  if (seeing > 0) seeing--;
  Uint32 now = SDL_GetTicks();
  if (up.at && (Sint32)(now - up.at) < 0 && (Sint32)(now - up.rep) >= 0) {
    SDL_Event r = up.e; r.type = SDL_KEYDOWN; r.key.state = SDL_PRESSED; r.key.repeat = 1; up.rep = now + 60; SDL_PushEvent(&r); }
  if (up.at && (Sint32)(now - up.at) >= 0) { up.at = 0; SDL_PushEvent(&up.e); }
  // Equal to the last frame or to the one before (a cache that alternates).
  if (hashNow == hashBefore || hashNow == hashOlder) job.same++; else job.same = 0;
  hashOlder = hashBefore; hashBefore = hashNow; hashNow = 1469598103934665603ull;
  if (job.kind == 's' || job.kind == 'w') {
    int late = (Sint32)(now - job.at) >= 0;
    if (late || (job.kind == 's' && job.same >= 6 && !(live_tv_busy && live_tv_busy()) && now - job.start > 120 && !up.at)) {
      job.kind = 0; say(late ? "late\n" : "ok\n");
    }
  }
  serve();
  // Blind frames cost nothing: without this the loop would eat a whole CPU
  // re-drawing the same frame. 240 frames per second of app time are plenty.
  if (film) { double left = 5 - (wallNow() - wall0); if (left > 0.05) usleep((useconds_t)(left * 1000)); }
  if (blind) { double left = 1000.0 / 240 / speed - (wallNow() - wall0); if (left > 0.05) usleep((useconds_t)(left * 1000)); }
  nowIn.n = 0; cpu0 = cpuNow(); wall0 = wallNow();
}
