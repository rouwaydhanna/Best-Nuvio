// See truehd_out.h.
//
// THE WAY OUT. LG's `audiosink` in its pass-through mode takes "PCM" of 8 channels at
// 192 kHz whose samples are really an IEC 61937 stream, here TrueHD packed as MAT, and
// eARC carries it to the soundbar untouched. Three things have to happen around it, in
// this order, before the first buffer goes on:
//   1. the sample-rate converter the sink has just made is told to leave the samples
//      alone (/dev/lg/audio_uimc);
//   2. LG's audio service is told that a TrueHD stream is playing (UMI/register,
//      setQualityAttribute, UMI/connect), which is what switches eARC to pass-through;
//   3. the sink's format notice to LG's audio module is corrected on its way
//      (module_appsrc_push_event, below).
// Until eARC says it passes the stream on, every buffer is silenced: as PCM it is noise.
//
// THE CLIP IS IN THE ORDER OF THE WIRE, high byte first, although the sink is told S16LE
// (make-clip.py): the other way round everything here reports success and nothing is heard.
//
// Derived in part from `src/audio_bypass.c`, `bypass.rs` and `audio_service.rs` of Native
// Jelly (https://github.com/sostk/native-jelly/pull/86, copyright (c) 2026 sostk, based on
// PlxNative, copyright (c) 2026 Gleb Linnik and contributors, GPL-3.0-or-later), which
// follow Kodi's AudioBypassWebOS.cpp (https://github.com/xbmc/xbmc/pull/30556, copyright
// (C) 2026 Team Kodi, GPL-2.0-or-later). Changed here: no Starfish and no picture, a clip
// from a file, the system clock, fewer calls.
#ifndef _GNU_SOURCE
#define _GNU_SOURCE   // RTLD_NEXT, dladdr
#endif
#include "truehd_out.h"
#include "js.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define NOT_ASKED { THD_UNKNOWN, THD_UNKNOWN, THD_UNKNOWN, THD_UNKNOWN, THD_UNKNOWN, THD_UNKNOWN }

#define SAY(...) do { printf("[truehd] " __VA_ARGS__); putchar('\n'); fflush(stdout); } while (0)

// --- what the services answer -----------------------------------------------------------

void truehd_read_output(const char *json, TruehdTv *tv) {
  char out[64];
  if (!js_text(json, json + strlen(json), "soundOutput", out, sizeof out) || !out[0]) return;
  // "external_arc", and with an LG bar "external_arc_sound_alive" and the like. The mix
  // "tv_speaker_optical_arc" plays on the TV too and is not the bar alone.
  tv->soundbar = !strncmp(out, "external_arc", 12);
}

void truehd_read_arc(const char *json, TruehdTv *tv) {
  const char *end = json + strlen(json), *p;
  char s[64];
  if (js_text(json, end, "arcActivation", s, sizeof s) && s[0]) tv->earc = !strcasecmp(s, "eARC");
  p = js_array(json, end, "advancedEarcCapability");
  if (p) tv->takes = THD_NO;
  for (; p; p = js_next(js_end(p)))
    // LG writes a bar's TrueHD entry as "MAT2PCM" or "TrueHD".
    if (js_text(p, js_end(p), "audioCodingType", s, sizeof s) &&
        (!strncasecmp(s, "MAT", 3) || !strcasecmp(s, "TrueHD"))) tv->takes = THD_YES;
}

void truehd_read_digital(const char *json, TruehdTv *tv) {
  char s[64];
  if (js_text(json, json + strlen(json), "soundOutputDigital", s, sizeof s) && s[0])
    tv->passThrough = !strcasecmp(s, "passThrough");
}

// --- what the card sees -----------------------------------------------------------------

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;   // everything in this block
static int      state;
static TruehdTv found = NOT_ASKED;
static float    heard = -1.0f;
static unsigned turn;        // of the card: a thread whose turn has passed only cleans up
static int      wants;       // the clip should be playing
static char     file[512];
static char     facts[2][128];   // what the services said, and what eARC does now

void truehd_facts(char *dst, size_t size) {
  pthread_mutex_lock(&lock);
  snprintf(dst, size, "%s%s%s", facts[0], facts[0][0] && facts[1][0] ? "  \xC2\xB7  " : "", facts[1]);
  pthread_mutex_unlock(&lock);
}

static int mine(unsigned my) {
  int r;
  pthread_mutex_lock(&lock); r = my == turn; pthread_mutex_unlock(&lock);
  return r;
}
static int wanted(unsigned my) {
  int r;
  pthread_mutex_lock(&lock); r = my == turn && wants; pthread_mutex_unlock(&lock);
  return r;
}
static void tell(unsigned my, int s, float at) {
  pthread_mutex_lock(&lock);
  // The end of a run gives its reason, unless the viewer stopped it meanwhile.
  if (my == turn && (wants || s < THD_STARTING)) {
    state = s; heard = at;
    if (s == THD_MIXED || s == THD_FAILED) wants = 0;
  }
  pthread_mutex_unlock(&lock);
}

static void *work(void *arg);

void truehd_open(const char *clip) {
  static const TruehdTv NOTHING = NOT_ASKED;
  pthread_t t;
  pthread_mutex_lock(&lock);
  turn++; wants = 0; heard = -1.0f; found = NOTHING; state = THD_CHECKING;
  facts[0][0] = facts[1][0] = 0;
  snprintf(file, sizeof file, "%s", clip);
  if (pthread_create(&t, NULL, work, (void *)(size_t)turn)) state = THD_FAILED;
  else pthread_detach(t);
  pthread_mutex_unlock(&lock);
}
void truehd_play(void) {
  pthread_mutex_lock(&lock);
  if (state == THD_READY || state == THD_MIXED || state == THD_FAILED) { wants = 1; state = THD_STARTING; }
  pthread_mutex_unlock(&lock);
}
void truehd_stop(void) {
  pthread_mutex_lock(&lock);
  if (state >= THD_STARTING) { wants = 0; heard = -1.0f; state = THD_READY; }
  pthread_mutex_unlock(&lock);
}
void truehd_close(void) {
  pthread_mutex_lock(&lock);
  if (state != THD_OFF) { turn++; wants = 0; heard = -1.0f; state = THD_OFF; }
  pthread_mutex_unlock(&lock);
}
int truehd_state(void) {
  int r;
  pthread_mutex_lock(&lock); r = state; pthread_mutex_unlock(&lock);
  return r;
}
void truehd_tv(TruehdTv *out) {
  pthread_mutex_lock(&lock); *out = found; pthread_mutex_unlock(&lock);
}
float truehd_at(void) {
  float r;
  pthread_mutex_lock(&lock); r = heard; pthread_mutex_unlock(&lock);
  return r;
}

#if defined(__linux__) && !defined(__EMSCRIPTEN__) && (!defined(NV_MAC_VIDEO) || defined(NV_TRUEHD_TEST))
// --- the TV -----------------------------------------------------------------------------
#include <dirent.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <sound/asound.h>
#include <stdint.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>
#include <zlib.h>

#define RATE        192000u
#define CHANNELS    8u
#define FRAME       61440u               // one MAT frame in its burst: 20 ms
#define FRAME_NS    20000000ull
#define LEAD_NS     300000000ull         // the first buffer is due this long after the start
#define QUEUE       (RATE * CHANNELS)    // half a second waits in appsrc
#ifndef SWITCH_MS
#define SWITCH_MS   8000                 // Native Jelly's bar switches in about one second
#endif
#define MIXED_MS    1500

static int64_t now_ms(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}
static void nap(int ms) { usleep((useconds_t)ms * 1000u); }

// ---- LG's audio service, on the bus ----
//
// UNDER A NAME, NEVER WITHOUT ONE: from a nameless caller UMI/register takes the TV's whole
// audio service down (measured by Native Jelly on a G6). "com.webos.avconnector.*" is what
// the role LG writes for a native app allows. The name is kept from the first question to
// the last goodbye: when its owner leaves the bus, the service drops the stream.

#define BUS_NAME "com.webos.avconnector.roroflix"

typedef struct { int code; char *message; const char *file; int line; const char *func; void *padding; unsigned long magic; } LsError;
typedef union { LsError e; char slack[256]; } LsErr;   // as NvLsError in video.c
typedef int (*LsFilter)(void *, void *, void *);
static struct {
  int  (*Register)(const char *, void **, void *);
  int  (*Unregister)(void *, void *);
  int  (*Attach)(void *, void *, void *);
  int  (*CallOneReply)(void *, const char *, const char *, LsFilter, void *, unsigned long *, void *);
  const char *(*Payload)(void *);
  int  (*ErrorInit)(void *);
  void (*ErrorFree)(void *);
  void *(*ctxNew)(void);
  int  (*ctxTurn)(void *, int);
  void (*ctxFree)(void *);
} ls;
static void    *bus, *busCtx;
static char     reply[4096];
#ifndef NV_TRUEHD_TEST
static unsigned replyFor, asked;
#endif

#ifndef NV_TRUEHD_TEST
static int onReply(void *h, void *msg, void *n) {
  (void)h;
  if ((unsigned)(size_t)n == asked) {   // a late answer to an older question is dropped
    const char *p = ls.Payload(msg);
    snprintf(reply, sizeof reply, "%s", p ? p : "");
    replyFor = asked;
  }
  return 1;
}
#endif

static void lsWhy(const char *what, LsErr *e) {
  SAY("%s: code=%d %.200s", what, e->e.code, e->e.message ? e->e.message : "");
  if (ls.ErrorFree && e->e.message) ls.ErrorFree(e);
}

#ifndef NV_TRUEHD_TEST
static int busOpen(void) {
  static unsigned n;
  char name[80];
  LsErr e;
  if (bus) return 1;
  if (!ls.ctxFree) {
    void *l = dlopen("libluna-service2.so.3", RTLD_NOW), *g = dlopen("libglib-2.0.so.0", RTLD_NOW);
    if (!l) l = dlopen("libluna-service2.so", RTLD_NOW);
    if (!l || !g) { SAY("no bus: %s", dlerror()); return 0; }
    *(void **)&ls.Register = dlsym(l, "LSRegister");
    *(void **)&ls.Unregister = dlsym(l, "LSUnregister");
    *(void **)&ls.Attach = dlsym(l, "LSGmainContextAttach");
    *(void **)&ls.CallOneReply = dlsym(l, "LSCallOneReply");
    *(void **)&ls.Payload = dlsym(l, "LSMessageGetPayload");
    *(void **)&ls.ErrorInit = dlsym(l, "LSErrorInit");
    *(void **)&ls.ErrorFree = dlsym(l, "LSErrorFree");
    *(void **)&ls.ctxNew = dlsym(g, "g_main_context_new");
    *(void **)&ls.ctxTurn = dlsym(g, "g_main_context_iteration");
    if (!ls.Register || !ls.Unregister || !ls.Attach || !ls.CallOneReply || !ls.Payload || !ls.ctxNew || !ls.ctxTurn) {
      SAY("no bus: a function is missing"); return 0;
    }
    *(void **)&ls.ctxFree = dlsym(g, "g_main_context_unref");
    if (!ls.ctxFree) return 0;
  }
  snprintf(name, sizeof name, "%s-%d-%u", BUS_NAME, (int)getpid(), n++);
  memset(&e, 0, sizeof e);
  if (ls.ErrorInit) ls.ErrorInit(&e);
  if (!ls.Register(name, &bus, &e) || !bus) { lsWhy("the bus refused the name", &e); bus = NULL; return 0; }
  busCtx = ls.ctxNew();
  if (!ls.Attach(bus, busCtx, &e)) {
    lsWhy("attach", &e);
    ls.Unregister(bus, NULL);
    ls.ctxFree(busCtx);
    bus = busCtx = NULL;
    return 0;
  }
  return 1;
}
#endif

static void busClose(void) {
  LsErr e;
  if (!bus) return;
  memset(&e, 0, sizeof e);
  if (ls.ErrorInit) ls.ErrorInit(&e);
  // A handle that will not leave still uses its context: that one stays, then.
  if (ls.Unregister(bus, &e)) ls.ctxFree(busCtx); else lsWhy("unregister", &e);
  bus = busCtx = NULL;
}

// Asks and waits. The answer is in `reply`, "" when there was none.
static int call(const char *method, const char *load, int ms) {
#ifdef NV_TRUEHD_TEST
  extern int truehd_test_call(const char *, const char *, char *, size_t);
  (void)ms;
  return truehd_test_call(method, load, reply, sizeof reply);
#else
  char uri[160];
  LsErr e;
  unsigned long token = 0;
  int64_t until = now_ms() + ms;
  reply[0] = 0;
  if (!bus) return 0;
  snprintf(uri, sizeof uri, "luna://com.webos.%s", method);
  memset(&e, 0, sizeof e);
  if (ls.ErrorInit) ls.ErrorInit(&e);
  asked++;
  if (!ls.CallOneReply(bus, uri, load, onReply, (void *)(size_t)asked, &token, &e)) { lsWhy(method, &e); return 0; }
  while (replyFor != asked && now_ms() < until)
    if (!ls.ctxTurn(busCtx, 0)) nap(4);
  if (replyFor != asked) { SAY("%s: no answer in %d ms", method, ms); asked++; return 0; }
  SAY("%s -> %.900s", method, reply);
  return strstr(reply, "\"returnValue\":true") != NULL || strstr(reply, "\"returnValue\": true") != NULL;
#endif
}

// ---- GStreamer, as LG's own libraries load it ----

typedef struct { size_t type; int refs, lockstate; unsigned flags; void *copy, *dispose, *free; unsigned privN; void *priv; } Mini;
typedef struct { Mini mini; void *pool; uint64_t pts, dts, duration; } BufferHead;   // GstBuffer's public start
typedef struct { int type; unsigned long id; void *data; } ProbeInfo;               // GstPadProbeInfo's
typedef struct { uint32_t domain; int code; char *message; } GErr;
enum { ST_NULL = 1, ST_PAUSED = 3, ST_PLAYING = 4 };

#define GST_FUNCS(X) \
  X(int,      init_check, "gst_init_check", (int *, char ***, void **)) \
  X(void *,   factory_find, "gst_element_factory_find", (const char *)) \
  X(void *,   feature_load, "gst_plugin_feature_load", (void *)) \
  X(size_t,   factory_type, "gst_element_factory_get_element_type", (void *)) \
  X(void *,   class_ref, "g_type_class_ref", (size_t)) \
  X(void,     class_unref, "g_type_class_unref", (void *)) \
  X(void *,   class_property, "g_object_class_find_property", (void *, const char *)) \
  X(void,     unref, "gst_object_unref", (void *)) \
  X(void *,   parse_launch, "gst_parse_launch", (const char *, GErr **)) \
  X(void *,   by_name, "gst_bin_get_by_name", (void *, const char *)) \
  X(int,      set_state, "gst_element_set_state", (void *, int)) \
  X(void *,   static_pad, "gst_element_get_static_pad", (void *, const char *)) \
  X(unsigned long, add_probe, "gst_pad_add_probe", (void *, int, int (*)(void *, ProbeInfo *, void *), void *, void *)) \
  X(void *,   buffer_new, "gst_buffer_new_allocate", (void *, size_t, void *)) \
  X(size_t,   buffer_fill, "gst_buffer_fill", (void *, size_t, const void *, size_t)) \
  X(size_t,   buffer_size, "gst_buffer_get_size", (void *)) \
  X(size_t,   buffer_memset, "gst_buffer_memset", (void *, size_t, uint8_t, size_t)) \
  X(void *,   writable, "gst_mini_object_make_writable", (void *)) \
  X(void,     mini_unref, "gst_mini_object_unref", (void *)) \
  X(void *,   system_clock, "gst_system_clock_obtain", (void)) \
  X(void,     use_clock, "gst_pipeline_use_clock", (void *, void *)) \
  X(uint64_t, clock_time, "gst_clock_get_time", (void *)) \
  X(uint64_t, base_time, "gst_element_get_base_time", (void *)) \
  X(void *,   latency_new, "gst_query_new_latency", (void)) \
  X(int,      query, "gst_element_query", (void *, void *)) \
  X(void,     latency_read, "gst_query_parse_latency", (void *, int *, uint64_t *, uint64_t *)) \
  X(void *,   get_bus, "gst_element_get_bus", (void *)) \
  X(void *,   pop, "gst_bus_pop_filtered", (void *, int)) \
  X(void,     read_error, "gst_message_parse_error", (void *, GErr **, char **)) \
  X(void,     error_free, "g_error_free", (GErr *)) \
  X(void,     free, "g_free", (void *)) \
  X(void,     set, "g_object_set", (void *, const char *, ...)) \
  X(void,     get, "g_object_get", (void *, const char *, ...)) \
  X(void,     emit, "g_signal_emit_by_name", (void *, const char *, ...))

static struct {
#define X(ret, name, sym, args) ret (*name) args;
  GST_FUNCS(X)
#undef X
} gst;
static int gstUp;

static int gstLoad(void) {
  static const char *const LIBS[] = { "libgstreamer-1.0.so.0", "libgobject-2.0.so.0", "libglib-2.0.so.0" };
  void *lib[3];
  GErr *why = NULL;
  int i, missing = 0;
  if (gstUp) return 1;
  for (i = 0; i < 3; i++)
    if (!(lib[i] = dlopen(LIBS[i], RTLD_LAZY))) { SAY("%s: %s", LIBS[i], dlerror()); return 0; }
#define X(ret, name, sym, args) \
  for (i = 0, *(void **)&gst.name = NULL; i < 3 && !gst.name; i++) *(void **)&gst.name = dlsym(lib[i], sym); \
  if (!gst.name) { SAY("%s is missing", sym); missing++; }
  GST_FUNCS(X)
#undef X
  if (missing) return 0;
  if (!gst.init_check(NULL, NULL, (void **)&why)) { SAY("gst_init: %s", why && why->message ? why->message : "?"); return 0; }
  return gstUp = 1;
}

// ---- LG's audio devices ----

#define UIMC "/dev/lg/audio_uimc"

// What eARC sends now, five numbers; 0 = the TV does not say. The second is the codec (6 is
// TrueHD on Native Jelly's G6, 7 DD+, 1 PCM), the last is 1 while the TV mixes. ONLY READ:
// Kodi writes this control too, Native Jelly found that it need not be.
static int earcSends(long *is) {
#ifdef NV_TRUEHD_TEST
  extern int truehd_test_earc(long *);
  return truehd_test_earc(is);
#else
  static int fd = -2;
  struct snd_ctl_elem_value v;
  if (fd == -2) fd = open("/dev/snd/controlC0", O_RDONLY | O_CLOEXEC);
  memset(&v, 0, sizeof v);
  v.id.iface = SNDRV_CTL_ELEM_IFACE_MIXER;
  strncpy((char *)v.id.name, "Sndout EARC Outputtype", sizeof v.id.name - 1);
  if (fd < 0 || ioctl(fd, SNDRV_CTL_IOCTL_ELEM_READ, &v) < 0) return 0;
  for (int i = 0; i < 5; i++) is[i] = v.value.integer.value[i];
  return 1;
#endif
}
// Does it still mix? 1 yes, 0 it passes the stream on, -1 the TV does not say.
static int mixing(void) {
  long is[5];
  return earcSends(is) ? is[4] == 1 : -1;
}
// For the card and the log: each change of what eARC sends.
static void noteEarc(unsigned my, unsigned buffers) {
  static long was[5];
  long is[5];
  if (!earcSends(is)) return;
  if (memcmp(is, was, sizeof is)) SAY("eARC sends %ld %ld %ld %ld %ld, buffer %u", is[0], is[1], is[2], is[3], is[4], buffers);
  memcpy(was, is, sizeof is);
  pthread_mutex_lock(&lock);
  if (my == turn) {
    snprintf(facts[1], sizeof facts[1], "eARC %ld %ld %ld %ld %ld  \xC2\xB7  %u", is[0], is[1], is[2], is[3], is[4], buffers);
    found.sends = is[0] == 2 && is[1] == 6 && is[4] != 1;
  }
  pthread_mutex_unlock(&lock);
}

// The sample-rate converters now in LG's audio graph.
static int converters(unsigned *uid, int max) {
  DIR *d = opendir("/proc/aaudio/instances");
  struct dirent *e;
  int n = 0;
  if (!d) return 0;
  while (n < max && (e = readdir(d))) {
    char path[300], to[300];
    ssize_t len;
    snprintf(path, sizeof path, "/proc/aaudio/instances/%s", e->d_name);
    if ((len = readlink(path, to, sizeof to - 1)) <= 0) continue;
    to[len] = 0;
    if (strstr(to, "/srcbin/")) uid[n++] = (unsigned)strtoul(e->d_name, NULL, 16);
  }
  closedir(d);
  return n;
}

static void converterLeaves(unsigned uid) {   // in = out: 192 kHz, 8 channels, 16 bit
  struct { uint32_t command, identifier, sender, action, option, target, event, length, format[8]; } m =
    { 0x50020020u /* PCMCVT_SET_ALLFMT */, 0, 0, 1, 0, uid, 0, 32, { RATE, CHANNELS, 16, 0, 0, RATE, CHANNELS, 16 } };
  struct { int32_t timeout; uint32_t length; uint64_t message; } r = { 0, 32, (uint64_t)(uintptr_t)&m };
  int fd = open(UIMC, O_RDWR | O_CLOEXEC);
  if (fd < 0 || ioctl(fd, _IOW('M', 2, r), &r) < 0) SAY("converter %08x: %s", uid, strerror(errno));
  else SAY("converter %08x leaves the stream alone", uid);
  if (fd >= 0) close(fd);
}

// ---- the format notice ----
//
// LG's sink tells LG's audio module what is coming with module_appsrc_push_event. This
// program exports the same name (tools/arm.sh, --export-dynamic-symbol), so the sink's call
// lands here first; while the clip plays the notice is corrected as Kodi does it, then the
// real function gets it. The rest of the time it goes through as it came. LG documents
// neither, so the way through is a jump that keeps every register, not a C call.

static volatile int correcting;
static struct {
  void *push;
  int  (*getBool)(void *, const char *, int);
  void (*setBool)(void *, const char *, int);
  int  (*getInt)(void *, const char *, int);
  void (*setInt)(void *, const char *, int);
} ev;
static pthread_once_t evOnce = PTHREAD_ONCE_INIT;
static void *evCaller;

static void evFind(void) {
  Dl_info who;
  void *lib = dladdr(evCaller, &who) ? dlopen(who.dli_fname, RTLD_LAZY | RTLD_NOLOAD) : NULL;
#define E(field, sym) do { \
    if (lib) *(void **)&ev.field = dlsym(lib, sym); \
    if (!ev.field) *(void **)&ev.field = dlsym(RTLD_NEXT, sym); } while (0)
  E(push, "module_appsrc_push_event");
  E(getBool, "aud_event_value_get_bool"); E(setBool, "aud_event_value_set_bool");
  E(getInt, "aud_event_value_get_int");   E(setInt, "aud_event_value_set_int");
#undef E
}

void *nv_truehd_event(void *source, void *event, void *caller) __attribute__((used, visibility("hidden")));
void *nv_truehd_event(void *source, void *event, void *caller) {
  static const char LFE[] = "ch-mapping-lfe-c";
  (void)source;
  evCaller = caller;
  pthread_once(&evOnce, evFind);
  if (correcting && ev.push && ev.getBool && ev.setBool && ev.getInt && ev.setInt && ev.getBool(event, LFE, 0)) {
    SAY("format notice: rate %d, data-rate %d, channels %d, acmod %d", ev.getInt(event, "rate", 0),
        ev.getInt(event, "data-rate", 0), ev.getInt(event, "channels", 0), ev.getInt(event, "acmod", 0));
    ev.setBool(event, LFE, 0);
    ev.setInt(event, "data-rate", ev.getInt(event, "rate", 0));
    if (ev.getInt(event, "channels", 0) == 8) ev.setInt(event, "acmod", 3);   // 7.1
  }
  return ev.push;
}

#ifdef __arm__
#ifdef __thumb__
#define THD_BACK ".thumb\n"
#else
#define THD_BACK ".arm\n"
#endif
__asm__(".pushsection .text.module_appsrc_push_event,\"ax\",%progbits\n"
        ".global module_appsrc_push_event\n"
        ".type module_appsrc_push_event, %function\n"
        ".balign 4\n"
        ".arm\n"
        "module_appsrc_push_event:\n"
        ".fnstart\n"
        ".save {r0-r4, lr}\n"
        "    push {r0-r4, lr}\n"      // r4 only keeps the stack on 8 bytes
        "    mov r2, lr\n"
        "    bl nv_truehd_event\n"
        "    mov ip, r0\n"
        "    pop {r0-r4, lr}\n"
        "    cmp ip, #0\n"
        "    bxne ip\n"
        "    mvn r0, #0\n"            // no such function on this TV: -1
        "    bx lr\n"
        ".fnend\n"
        ".size module_appsrc_push_event, . - module_appsrc_push_event\n"
        ".popsection\n" THD_BACK);
#else
int module_appsrc_push_event(void *source, void *event);
int module_appsrc_push_event(void *source, void *event) {
  void *f = nv_truehd_event(source, event, __builtin_return_address(0));
  return f ? ((int (*)(void *, void *))f)(source, event) : -1;
}
#endif

// ---- does this TV have it all? ----

static int sinkClass(void) {
  void *factory = gst.factory_find("audiosink"), *loaded, *c;
  size_t type;
  int r;
  if (!factory) { SAY("no audiosink"); return 0; }
  loaded = gst.feature_load(factory);
  gst.unref(factory);
  if (!loaded) { SAY("audiosink does not load"); return 0; }
  type = gst.factory_type(loaded);
  gst.unref(loaded);
  if (!type || !(c = gst.class_ref(type))) return 0;
  r = gst.class_property(c, "pcm-bypass") && gst.class_property(c, "pcm-multi-ch");
  gst.class_unref(c);
  SAY("audiosink %s its pass-through properties", r ? "has" : "is without");
  return r;
}

static int has(const char *lib, const char *sym) {
#ifdef NV_TRUEHD_TEST
  (void)lib; (void)sym; return 1;
#else
  void *l = dlopen(lib, RTLD_LAZY);
  int r = l && dlsym(l, sym) != NULL;
  if (!r) SAY("%s: no %s", lib, sym);
  return r;   // left open: the sink uses both
#endif
}

// The text of `key` in the last answer; without it the error, "-" for no answer at all.
static void said(const char *key, char *dst, size_t size) {
  const char *end = reply + strlen(reply);
  int error;
  if (js_text(reply, end, key, dst, size) && dst[0]) return;
  error = (int)js_num(reply, end, "errorCode", 0);
  if (error) snprintf(dst, size, "error %d", error);
  else snprintf(dst, size, "%s", reply[0] ? "?" : "-");
}

static void check(unsigned my, TruehdTv *tv) {
  char out[40], arc[24], digital[24];
  unsigned uid[64];
  const int m = mixing();
  tv->parts = gstLoad() && sinkClass() &&
              has("libaabase.so.1", "module_appsrc_push_event") && has("libaudcommon.so.1", "aud_event_value_set_int");
#ifndef NV_TRUEHD_TEST
  if (access(UIMC, R_OK | W_OK)) { SAY("%s: %s", UIMC, strerror(errno)); tv->parts = 0; }
  if (!busOpen()) tv->parts = 0;
#endif
  if (m < 0) tv->parts = 0;   // it could not be told when to stay silent
  SAY("eARC %s, %d converters", m < 0 ? "does not say" : m ? "mixes" : "passes through", converters(uid, 64));
  if (call("service.audio/getSoundOutput", "{}", 1500)) truehd_read_output(reply, tv);
  said("soundOutput", out, sizeof out);
  if (call("service.arccontroller/getARCState", "{}", 1500)) truehd_read_arc(reply, tv);
  said("arcActivation", arc, sizeof arc);
  if (call("settingsservice/getSystemSettings", "{\"category\":\"sound\",\"keys\":[\"soundOutputDigital\"]}", 1500))
    truehd_read_digital(reply, tv);
  said("soundOutputDigital", digital, sizeof digital);
  pthread_mutex_lock(&lock);
  if (my == turn) snprintf(facts[0], sizeof facts[0], "%s  \xC2\xB7  %s  \xC2\xB7  %s", out, arc, digital);
  pthread_mutex_unlock(&lock);
  SAY("parts=%d soundbar=%d earc=%d takes=%d pass-through=%d", tv->parts, tv->soundbar, tv->earc, tv->takes, tv->passThrough);
}

// ---- the clip ----

#define UMI_MIXER "\"source\":\"AMIXER\",\"sourcePort\":4,\"sink\":\"MAIN\""
#define UMI_KIND  "\"pipelineAttribute\":{\"sourceType\":\"MEDIA\",\"sourceAttribute\":\"MEDIA\",\"playFormatType\":\"media\"}"

static struct {
  void *pipe, *source, *sink;
  char  id[96];                  // "pipelineId":"...","streamType":"umimedia"
  unsigned before[64];           // converters that were there without us
  int   nBefore, told;
  volatile unsigned buffers;     // seen at the sink
  volatile int connected;        // the three calls are done
} P;

static void announce(void) {
  char load[768];
  snprintf(load, sizeof load, "{%s}", P.id);
  call("service.audio/UMI/register", load, 2000);
  // "immersive" is Atmos: this clip has none, FFmpeg cannot make it.
  snprintf(load, sizeof load, "{\"categoryType\":\"audioInputInfo\",\"requestType\":\"setAudioInputInfo\","
           "\"pipelineInfo\":{%s,\"resource\":\"AMIXER4\",\"sourceType\":\"MEDIA\",\"sourceAttribute\":\"MEDIA\","
           "\"contentType\":\"movie\",\"pipelinetype\":\"audiovideo\"},"
           "\"categoryInfo\":{\"codec\":\"truehd\",\"channel\":\"8\",\"immersive\":\"none\"}}", P.id);
  call("service.audio/tv/setQualityAttribute", load, 2000);
  snprintf(load, sizeof load, "{%s," UMI_MIXER "," UMI_KIND ",\"activate\":true}", P.id);
  call("service.audio/UMI/connect", load, 2000);
}

// On GStreamer's own thread, before each buffer enters the sink.
static int onBuffer(void *pad, ProbeInfo *info, void *unused) {
  unsigned n = P.buffers;
  (void)pad; (void)unused;
  if (n == 0) {
    unsigned uid[64], new_ = 0;
    int i, j, count = converters(uid, 64);
    gst.set(P.sink, "pcm-multi-ch", 0, NULL);
    for (i = 0; i < count; i++) {
      for (j = 0; j < P.nBefore && P.before[j] != uid[i]; j++) {}
      if (j == P.nBefore) new_ = uid[i];
    }
    if (new_) converterLeaves(new_); else SAY("no new converter among %d", count);
    P.told = 1;
    announce();
    P.connected = 1;
  } else {
    if (n == 1) gst.set(P.sink, "pcm-multi-ch", 1, NULL);
    if (mixing() != 0) {
      info->data = gst.writable(info->data);
      gst.buffer_memset(info->data, 0, 0, gst.buffer_size(info->data));
    }
  }
  P.buffers = n + 1;
  return 1;   // GST_PAD_PROBE_OK
}

static int pipeUp(void) {
  static unsigned seq;
  char desc[640];
  GErr *why = NULL;
  void *pad, *clock;
  memset(&P, 0, sizeof P);
  // An id of its own; the service only wants it to be nobody else's.
  snprintf(P.id, sizeof P.id, "\"pipelineId\":\"%015llx%08x%08x\",\"streamType\":\"umimedia\"",
           (unsigned long long)time(NULL) & 0xfffffffffffffffull, (unsigned)getpid(), ++seq);
  snprintf(desc, sizeof desc,
           "appsrc name=source format=time max-bytes=%u caps=\"audio/x-raw,format=S16LE,acmod=(uint)0,es=(boolean)true,"
           "codec-str=(string)mat,clock-x4=(boolean)true,data-rate=(int)%u,data-channels=(int)%u,data-bps=(int)16,"
           "layout=interleaved,rate=%u,channels=%u,channel-mask=(bitmask)0xc3f\" ! "
           "audiosink name=sink mixer=true index=4 lipsync=true pcm-multi-ch=true", QUEUE, RATE, CHANNELS, RATE, CHANNELS);
  P.pipe = gst.parse_launch(desc, &why);
  if (why) { SAY("pipeline: %s", why->message ? why->message : "?"); gst.error_free(why); }
  if (!P.pipe) return 0;
  P.source = gst.by_name(P.pipe, "source");
  P.sink = gst.by_name(P.pipe, "sink");
  if (!P.source || !P.sink || !(pad = gst.static_pad(P.sink, "sink"))) { SAY("pipeline without its ends"); return 0; }
  P.nBefore = converters(P.before, 64);
  gst.add_probe(pad, 1 << 4 /* GST_PAD_PROBE_TYPE_BUFFER */, onBuffer, NULL, NULL);
  gst.unref(pad);
  clock = gst.system_clock();
  gst.use_clock(P.pipe, clock);
  gst.unref(clock);
  correcting = 1;
  return gst.set_state(P.pipe, ST_PAUSED) != 0;
}

static void pipeDown(void) {
  if (P.pipe) {
    gst.set_state(P.pipe, ST_NULL);   // GStreamer's thread is done after this
    if (P.source) gst.unref(P.source);
    if (P.sink) gst.unref(P.sink);
    gst.unref(P.pipe);
  }
  correcting = 0;
  if (P.told) {
    char load[512];
    snprintf(load, sizeof load, "{%s," UMI_MIXER "}", P.id);
    call("service.audio/UMI/disconnect", load, 2000);
    snprintf(load, sizeof load, "{%s," UMI_KIND "}", P.id);
    call("service.audio/UMI/unregister", load, 2000);
  }
  memset(&P, 0, sizeof P);
}

static int pipeError(void) {
  void *b = gst.get_bus(P.pipe), *msg = b ? gst.pop(b, 1 << 1 /* GST_MESSAGE_ERROR */) : NULL;
  if (b) gst.unref(b);
  if (msg) {
    GErr *why = NULL; char *more = NULL;
    gst.read_error(msg, &why, &more);
    SAY("pipeline: %s (%s)", why && why->message ? why->message : "?", more ? more : "");
    if (why) gst.error_free(why);
    gst.free(more);
    gst.mini_unref(msg);
  }
  return msg != NULL;
}

// Tops up appsrc. 0 = the clip cannot be read or the sink has gone.
static int feed(gzFile f, uint64_t *frame) {
  for (int i = 0; i < 60; i++) {
    uint64_t level = 0;
    static unsigned char data[FRAME];
    void *b;
    int flow = 0;
    gst.get(P.source, "current-level-bytes", &level, NULL);
    if (level >= QUEUE) return 1;
    if (gzread(f, data, FRAME) != (int)FRAME && (gzrewind(f) || gzread(f, data, FRAME) != (int)FRAME)) {
      SAY("the clip cannot be read"); return 0;
    }
    if (!(b = gst.buffer_new(NULL, FRAME, NULL))) return 0;
    gst.buffer_fill(b, 0, data, FRAME);
    ((BufferHead *)b)->pts = LEAD_NS + (*frame)++ * FRAME_NS;
    gst.emit(P.source, "push-buffer", b, &flow);
    gst.mini_unref(b);
    if (flow < 0) { SAY("push-buffer: %d", flow); return 0; }
  }
  return 1;
}

static uint64_t latency(void) {
  void *q = gst.latency_new();
  int live = 0;
  uint64_t least = 0, most = 0;
  if (gst.query(P.pipe, q)) gst.latency_read(q, &live, &least, &most);
  gst.mini_unref(q);
  return least < 5000000000ull ? least : 0;
}

static void run(unsigned my) {
  char path[512];
  gzFile f;
  uint64_t frame = 0, late = 0;
  int64_t started = now_ms(), played = 0, mixedAt = 0;
  int end = THD_READY, m;
  pthread_mutex_lock(&lock); snprintf(path, sizeof path, "%s", file); pthread_mutex_unlock(&lock);
  f = gzopen(path, "rb");
  if (!f) SAY("no clip: %s", path);
  if (!f || !pipeUp()) end = THD_FAILED;
  while (end == THD_READY && wanted(my)) {
    if (!feed(f, &frame) || pipeError()) { end = THD_FAILED; break; }
    m = mixing();
    noteEarc(my, P.buffers);
    if (!played) {
      if (P.connected && m == 0) {
        SAY("eARC passes through after %lld ms", (long long)(now_ms() - started));
        if (!gst.set_state(P.pipe, ST_PLAYING)) { end = THD_FAILED; break; }
        played = now_ms();
      } else if (now_ms() - started > SWITCH_MS + (P.told && !P.connected ? 6000 : 0)) {
        SAY("%s", P.connected ? "eARC still mixes" : "no buffer reached the sink");
        end = P.connected ? THD_MIXED : THD_FAILED;
      }
    } else {
      uint64_t base = gst.base_time(P.pipe), t;
      void *clock = gst.system_clock();
      t = gst.clock_time(clock);
      gst.unref(clock);
      if (!late && now_ms() - played > 1000) { late = latency() + 1; SAY("latency %llu ms", (unsigned long long)(late / 1000000)); }
      if (m == 0) mixedAt = 0;
      else if (!mixedAt) mixedAt = now_ms();
      else if (now_ms() - mixedAt > MIXED_MS) { SAY("eARC went back to mixing"); end = THD_MIXED; break; }
      if (base && t > base + LEAD_NS + late)
        tell(my, THD_PLAYING, (float)fmod((double)(t - base - LEAD_NS - late) / 1e9, THD_CLIP_S));
      else tell(my, THD_PLAYING, -1.0f);
    }
    nap(15);
  }
  if (P.pipe) SAY("over: %u buffers at the sink, %llu ms played", P.buffers, played ? (unsigned long long)(now_ms() - played) : 0ull);
  pipeDown();
  if (f) gzclose(f);
  if (end != THD_READY) tell(my, end, -1.0f);
}

static void *work(void *arg) {
  static pthread_mutex_t one = PTHREAD_MUTEX_INITIALIZER;   // the card before may still be leaving
  const unsigned my = (unsigned)(size_t)arg;
  TruehdTv tv = NOT_ASKED;
  pthread_mutex_lock(&one);
  if (mine(my)) {
    check(my, &tv);
    pthread_mutex_lock(&lock); if (my == turn) found = tv; pthread_mutex_unlock(&lock);
    tell(my, THD_READY, -1.0f);
  }
  while (mine(my)) {
    if (wanted(my)) run(my);
    nap(20);
  }
  busClose();
  pthread_mutex_unlock(&one);
  return NULL;
}

#else
// --- a pretend TV, for the preview and the walks -----------------------------------------
// NV_TRUEHD says which: "no-parts", "speakers", "arc" (an old link), "mixes", "other" (it
// says nothing of eARC and calls the TrueHD something else), or one where all of it works.
#ifndef __EMSCRIPTEN__
#include <SDL2/SDL.h>   // its clock, which the walks run faster than the wall's
#include <math.h>
#include <unistd.h>
static double seconds(void) { return SDL_GetTicks() / 1000.0 + 0.001; }
static void *work(void *arg) {
  const unsigned my = (unsigned)(size_t)arg;
  const char *as = getenv("NV_TRUEHD");
  double since = 0;
  if (!as) as = "";
  usleep(500000);
  pthread_mutex_lock(&lock);
  if (my == turn) {
    TruehdTv tv = { strcmp(as, "no-parts") != 0, strcmp(as, "speakers") != 0, strcmp(as, "arc") != 0, strcmp(as, "arc") != 0, strcmp(as, "mixes") != 0, strcmp(as, "other") != 0 };
    if (!strcmp(as, "speakers") || !tv.sends) tv.earc = tv.takes = THD_UNKNOWN;
    found = tv; state = THD_READY;
    snprintf(facts[0], sizeof facts[0], "%s", !strcmp(as, "speakers") ? "tv_speaker" : "external_arc  \xC2\xB7  eARC  \xC2\xB7  passThrough");
  }
  pthread_mutex_unlock(&lock);
  while (mine(my)) {
    if (!wanted(my)) since = 0;
    else if (since == 0) since = seconds();
    else if (seconds() - since > 1.2) {
      if (!strcmp(as, "mixes")) tell(my, THD_MIXED, -1.0f);
      else tell(my, THD_PLAYING, (float)fmod(seconds() - since - 1.2, THD_CLIP_S));
      pthread_mutex_lock(&lock);
      snprintf(facts[1], sizeof facts[1], "eARC 2 %d 0 0 %d  \xC2\xB7  %d", !strcmp(as, "other") ? 1 : 6, !strcmp(as, "mixes"),
               (int)((seconds() - since) * 50));
      pthread_mutex_unlock(&lock);
    }
    usleep(15000);
  }
  return NULL;
}
#else
static void *work(void *arg) { tell((unsigned)(size_t)arg, THD_FAILED, -1.0f); return NULL; }
#endif
#endif
