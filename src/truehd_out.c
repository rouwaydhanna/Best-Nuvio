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
// from a file, fewer calls.
#ifndef _GNU_SOURCE
#define _GNU_SOURCE   // RTLD_NEXT, dladdr
#endif
#include "truehd_out.h"
#include "js.h"
#include "tv_bus.h"
#include "lg_opening.h"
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
static void    *lead;        // GStreamer pipeline of the picture the sound belongs to
static int      sounding;    // a run has not cleaned up yet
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
void truehd_with(void *pipeline) {
  pthread_mutex_lock(&lock); lead = pipeline; pthread_mutex_unlock(&lock);
}
int truehd_quiet(void) {
  int r;
  pthread_mutex_lock(&lock); r = !sounding && !wants; pthread_mutex_unlock(&lock);
  return r;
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
#define LEAD_NS     THD_LEAD_NS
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
// The name is kept from the first question to the last goodbye: when its owner leaves the
// bus, the service drops the stream.
static char   reply[4096];
#ifdef NV_TRUEHD_TEST
int truehd_test_call(const char *method, const char *load, char *dst, size_t size);
static int call(const char *method, const char *load, int ms) { (void)ms; return truehd_test_call(method, load, reply, sizeof reply); }
static void busClose(void) {}
#else
static TvBus *bus;
static int call(const char *method, const char *load, int ms) { return tv_bus_ask(bus, method, load, reply, sizeof reply, ms); }
static void busClose(void) { tv_bus_close(bus); bus = NULL; }
#endif

// ---- GStreamer, as LG's own libraries load it ----

typedef struct { size_t type; int refs, lockstate; unsigned flags; void *copy, *dispose, *free; unsigned privN; void *priv; } Mini;
typedef struct { Mini mini; void *pool; uint64_t pts, dts, duration; } BufferHead;   // GstBuffer's public start
typedef struct { int type; unsigned long id; void *data; } ProbeInfo;               // GstPadProbeInfo's
typedef struct { uint32_t domain; int code; char *message; } GErr;
typedef struct { size_t type; uint64_t data[2]; } Value;                            // GValue
#define NO_TIME ((uint64_t)-1)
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
  X(void,     set_base_time, "gst_element_set_base_time", (void *, uint64_t)) \
  X(void,     set_start_time, "gst_element_set_start_time", (void *, uint64_t)) \
  X(void *,   get_clock, "gst_element_get_clock", (void *)) \
  X(int,      get_state, "gst_element_get_state", (void *, int *, int *, uint64_t)) \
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
  X(void,     emit, "g_signal_emit_by_name", (void *, const char *, ...)) \
  X(void *,   ref, "gst_object_ref", (void *)) \
  X(void *,   elements, "gst_bin_iterate_recurse", (void *)) \
  X(int,      iter_next, "gst_iterator_next", (void *, Value *)) \
  X(void,     iter_again, "gst_iterator_resync", (void *)) \
  X(void,     iter_free, "gst_iterator_free", (void *)) \
  X(void *,   value_object, "g_value_get_object", (const Value *)) \
  X(void,     value_reset, "g_value_reset", (Value *)) \
  X(void,     value_unset, "g_value_unset", (Value *)) \
  X(void *,   factory_of, "gst_element_get_factory", (void *)) \
  X(const char *, factory_says, "gst_element_factory_get_metadata", (void *, const char *)) \
  X(void *,   sticky, "gst_pad_get_sticky_event", (void *, int, unsigned)) \
  X(unsigned, event_seq, "gst_event_get_seqnum", (void *)) \
  X(void,     event_segment, "gst_event_copy_segment", (void *, void *)) \
  X(void *,   segment_new, "gst_segment_new", (void)) \
  X(void,     segment_free, "gst_segment_free", (void *)) \
  X(uint64_t, segment_running, "gst_segment_to_running_time", (const void *, int, uint64_t)) \
  X(int,      send_event, "gst_element_send_event", (void *, void *)) \
  X(void *,   flush_start, "gst_event_new_flush_start", (void)) \
  X(void *,   flush_stop, "gst_event_new_flush_stop", (int))

static struct {
#define X(ret, name, sym, args) ret (*name) args;
  GST_FUNCS(X)
#undef X
} gst;
static int gstUp;

static int gstOpen(void) {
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
static int gstLoad(void) {
  int r;
  pthread_mutex_lock(&lg_opening); r = gstOpen(); pthread_mutex_unlock(&lg_opening);
  return r;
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
  if (!bus && !(bus = tv_bus_open("roroflix"))) tv->parts = 0;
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
  int   atmos;
} P;

static void announce(void) {
  char load[768];
  snprintf(load, sizeof load, "{%s}", P.id);
  call("service.audio/UMI/register", load, 2000);
  // "immersive" is Atmos: the test's clip has none, FFmpeg cannot make it. A film that has it
  // has to say so, or the soundbar shows plain Dolby Audio.
  snprintf(load, sizeof load, "{\"categoryType\":\"audioInputInfo\",\"requestType\":\"setAudioInputInfo\","
           "\"pipelineInfo\":{%s,\"resource\":\"AMIXER4\",\"sourceType\":\"MEDIA\",\"sourceAttribute\":\"MEDIA\","
           "\"contentType\":\"movie\",\"pipelinetype\":\"audiovideo\"},"
           "\"categoryInfo\":{\"codec\":\"truehd\",\"channel\":\"8\",\"immersive\":\"%s\"}}", P.id, P.atmos ? "atmos" : "none");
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

static int pipeUp(int atmos) {
  static unsigned seq;
  char desc[640];
  GErr *why = NULL;
  void *pad, *clock;
  memset(&P, 0, sizeof P);
  P.atmos = atmos;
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

static uint64_t latency(void *pipe) {
  void *q = gst.latency_new();
  int live = 0;
  uint64_t least = 0, most = 0;
  if (gst.query(pipe, q)) gst.latency_read(q, &live, &least, &most);
  gst.mini_unref(q);
  return least < 5000000000ull ? least : 0;
}

// Two pipelines keep time together when they share a clock and the moment it counts from.
// 0 = the picture is not running yet.
static int joinPicture(void *picture) {
  int is = 0, next = 0;
  void *clock;
  gst.get_state(picture, &is, &next, 0);
  if (is != ST_PLAYING || !(clock = gst.get_clock(picture))) return 0;
  gst.use_clock(P.pipe, clock);
  gst.unref(clock);
  gst.set_start_time(P.pipe, NO_TIME);   // or it would choose a base time of its own
  gst.set_base_time(P.pipe, gst.base_time(picture));
  return 1;
}

// ---- the sound of a film (film_out.c) ----
//
// The film's own thread does all of this; the card's is not there then.
//
// WHEN A BURST IS HEARD. Both pipelines share a clock and the moment it counts from
// (joinPicture), and each shows a buffer at its *running time*. For the picture that is worked
// out from the segment that LG's player put on its video sink's pad, a new one after every
// jump. So the same segment turns the film's time into ours, and nothing goes out before
// the new one is there: until then it would be heard at the old place. (Native Jelly, on an
// LG G6: after a jump the base time may well stay what it was, only the segment tells.)

#define EV_SEGMENT ((70 << 8) | 14)     // GST_EVENT_SEGMENT
#ifndef FILM_SWITCH_MS
#define FILM_SWITCH_MS 8000
#endif
#define FILM_MIXED_MS  5000              // the soundbar drops out for about a second after a pause or a jump

static struct {
  void    *picture, *pad;                // its pipeline, and its video sink's
  int      looks, atmos, playing, waits, state;
  unsigned old;                          // the segment before the jump
  int64_t  since, mixedAt, lookedAt;
} L;

static void *videoPad(void *bin) {
  void *it = gst.elements(bin), *pad = NULL;
  Value v = { 0, { 0, 0 } };
  int over = 0;
  while (it && !over && !pad) switch (gst.iter_next(it, &v)) {
    case 1: {   // GST_ITERATOR_OK
      void *e = gst.value_object(&v), *f = e ? gst.factory_of(e) : NULL;
      const char *says = f ? gst.factory_says(f, "klass") : NULL;
      if (L.looks == 1 && says) SAY("in the picture's pipeline: %s", says);
      if (says && strstr(says, "Sink") && strstr(says, "Video")) pad = gst.static_pad(e, "sink");
      gst.value_reset(&v);
      break; }
    case 2: gst.iter_again(it); break;
    default: over = 1;
  }
  if (v.type) gst.value_unset(&v);
  if (it) gst.iter_free(it);
  return pad;
}

// The picture's segment, to be freed; NULL = none yet, or still the one from before the jump.
static void *segmentNow(void) {
  void *event, *s;
  unsigned seq;
  if (!L.pad && L.picture && now_ms() - L.lookedAt >= 20) {
    L.looks++; L.lookedAt = now_ms();
    if ((L.pad = videoPad(L.picture))) SAY("timed by the picture's sink");
  }
  if (!L.pad || !(event = gst.sticky(L.pad, EV_SEGMENT, 0))) return NULL;
  seq = gst.event_seq(event);
  s = L.waits && seq == L.old ? NULL : gst.segment_new();
  if (s) { gst.event_segment(event, s); L.old = seq; L.waits = 0; }
  gst.mini_unref(event);
  return s;
}

int truehd_film_ready(void) {
  TruehdTv tv = NOT_ASKED;
  pthread_mutex_lock(&lock);
  const unsigned my = turn;
  const int free_ = state == THD_OFF && !sounding;
  pthread_mutex_unlock(&lock);
  if (!free_) return 0;
  check(my, &tv);
  if (tv.parts == THD_YES && tv.soundbar == THD_YES && tv.earc != THD_NO && tv.takes != THD_NO && tv.passThrough != THD_NO) return 1;
  busClose();
  return 0;
}

void truehd_film_open(void *picture, int atmos) {
  memset(&L, 0, sizeof L);
  L.picture = picture ? gst.ref(picture) : NULL;
  L.atmos = atmos; L.since = now_ms();
  L.state = L.picture ? THD_STARTING : THD_FAILED;
}

int truehd_film_feed(const unsigned char *burst, long long ns) {
  uint64_t level = 0, at;
  void *s, *b;
  int flow = 0;
  if (L.state < THD_STARTING || L.state > THD_PLAYING) return -1;
  if (P.pipe) {
    gst.get(P.source, "current-level-bytes", &level, NULL);
    if (level >= QUEUE) return 0;
  }
  if (!(s = segmentNow())) return 0;
  at = ns < 0 ? NO_TIME : gst.segment_running(s, 3 /* GST_FORMAT_TIME */, (uint64_t)ns);
  gst.segment_free(s);
  if (at == NO_TIME) return 1;   // before the place the picture jumped to
  if (!P.pipe) { L.since = now_ms(); if (!pipeUp(L.atmos)) { L.state = THD_FAILED; return -1; } }
  if (!(b = gst.buffer_new(NULL, FRAME, NULL))) return -1;
  gst.buffer_fill(b, 0, burst, FRAME);
  ((BufferHead *)b)->pts = at;
  gst.emit(P.source, "push-buffer", b, &flow);
  gst.mini_unref(b);
  if (flow < 0) { SAY("push-buffer: %d", flow); L.state = THD_FAILED; return -1; }
  return 1;
}

static void filmPauses(void) {
  if (L.playing) gst.set_state(P.pipe, ST_PAUSED);
  L.playing = 0; L.mixedAt = 0;
}

void truehd_film_jump(void) {
  void *event;
  if (L.state < THD_STARTING || L.state > THD_PLAYING) return;
  if (P.pipe) {
    filmPauses();
    gst.send_event(P.source, gst.flush_start());
    gst.send_event(P.source, gst.flush_stop(0));
  }
  if (L.pad && (event = gst.sticky(L.pad, EV_SEGMENT, 0))) {
    L.old = gst.event_seq(event); L.waits = 1;
    gst.mini_unref(event);
  }
}

int truehd_film_step(void) {
  int is = 0, next = 0, m;
  if (L.state < THD_STARTING || L.state > THD_PLAYING || !P.pipe) return L.state;
  if (pipeError()) return L.state = THD_FAILED;
  m = mixing();
  noteEarc(turn, P.buffers);
  if (L.state == THD_STARTING) {
    if (P.connected && m == 0) { SAY("eARC passes through after %lld ms", (long long)(now_ms() - L.since)); L.state = THD_WAITING; }
    else if (now_ms() - L.since > FILM_SWITCH_MS) {
      SAY("%s", P.connected ? "eARC still mixes" : "no buffer reached the sink");
      return L.state = P.connected ? THD_MIXED : THD_FAILED;
    } else return L.state;
  }
  gst.get_state(L.picture, &is, &next, 0);
  if (is != ST_PLAYING) { filmPauses(); return L.state = THD_WAITING; }
  if (!L.playing || gst.base_time(P.pipe) != gst.base_time(L.picture)) {
    void *s;
    if (L.waits) { if (!(s = segmentNow())) return L.state; gst.segment_free(s); }
    if (L.playing) { SAY("the picture counts from another moment now"); filmPauses(); }
    if (!joinPicture(L.picture)) return L.state = THD_WAITING;
    if (!gst.set_state(P.pipe, ST_PLAYING)) return L.state = THD_FAILED;
    L.playing = 1; L.mixedAt = 0;
    SAY("with the picture, %u buffers so far", P.buffers);
  }
  L.state = THD_PLAYING;
  if (m == 0) L.mixedAt = 0;
  else if (!L.mixedAt) L.mixedAt = now_ms();
  else if (now_ms() - L.mixedAt > FILM_MIXED_MS) { SAY("eARC went back to mixing"); return L.state = THD_MIXED; }
  return L.state;
}

void truehd_film_close(void) {
  if (P.pipe) SAY("the film's sound is over: %u buffers at the sink", P.buffers);
  pipeDown();
  if (L.pad) gst.unref(L.pad);
  if (L.picture) gst.unref(L.picture);
  memset(&L, 0, sizeof L);
  busClose();
}

static void run(unsigned my) {
  char path[512];
  void *picture;
  gzFile f;
  uint64_t frame = 0, late = 0;
  int64_t started = now_ms(), played = 0, mixedAt = 0;
  int end = THD_READY, m;
  pthread_mutex_lock(&lock);
  snprintf(path, sizeof path, "%s", file);
  picture = lead; sounding = my == turn && wants;
  m = sounding;
  pthread_mutex_unlock(&lock);
  if (!m) return;   // stopped before it began
  f = gzopen(path, "rb");
  if (!f) SAY("no clip: %s", path);
  if (!f || !pipeUp(0)) end = THD_FAILED;
  while (end == THD_READY && wanted(my)) {
    if (!feed(f, &frame) || pipeError()) { end = THD_FAILED; break; }
    m = mixing();
    noteEarc(my, P.buffers);
    if (!played) {
      if (P.connected && m == 0 && picture && !joinPicture(picture)) tell(my, THD_WAITING, -1.0f);
      else if (P.connected && m == 0) {
        SAY("eARC passes through after %lld ms", (long long)(now_ms() - started));
        if (!gst.set_state(P.pipe, ST_PLAYING)) { end = THD_FAILED; break; }
        played = now_ms();
      } else if (now_ms() - started > SWITCH_MS + (P.told && !P.connected ? 6000 : 0)) {
        SAY("%s", P.connected ? "eARC still mixes" : "no buffer reached the sink");
        end = P.connected ? THD_MIXED : THD_FAILED;
      }
    } else {
      uint64_t base = gst.base_time(P.pipe), t;
      void *clock = gst.get_clock(P.pipe);
      t = clock ? gst.clock_time(clock) : 0;
      if (clock) gst.unref(clock);
      if (!late && now_ms() - played > 1000) {
        late = latency(P.pipe) + 1;
        SAY("latency %llu ms, of the picture %llu", (unsigned long long)(late / 1000000), picture ? latency(picture) / 1000000ull : 0ull);
      }
      if (picture && base != gst.base_time(picture)) {   // it stood still for a while
        SAY("the picture counts from another moment now");
        gst.set_state(P.pipe, ST_PAUSED);
        if (!joinPicture(picture)) { nap(15); continue; }
        gst.set_state(P.pipe, ST_PLAYING);
      }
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
  pthread_mutex_lock(&lock); sounding = 0; pthread_mutex_unlock(&lock);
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
int  truehd_film_ready(void) { return 0; }
void truehd_film_open(void *picture, int atmos) { (void)picture; (void)atmos; }
int  truehd_film_feed(const unsigned char *burst, long long ns) { (void)burst; (void)ns; return -1; }
void truehd_film_jump(void) {}
int  truehd_film_step(void) { return THD_FAILED; }
void truehd_film_close(void) {}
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
