// A pretend libplayerAPIs.so.1 and the libpf under it, for tests/dolby_out.sh and
// tests/film_out.sh: the parts of
// LG's in-process player that src/starfish.c calls, on this machine's GStreamer. Built as
// two libraries, because src/starfish.c steps in between the second one and GStreamer.
#include <gst/gst.h>

typedef struct {          // what it was asked for and what it got; read by the test
  char payload[2400];
  int  made, unmade, foreground, loads, plays, unloads, fed, wrongTime, wrongBytes, afterUnload, late;
  int  refuse, never, fails, full;                 // how it behaves
  unsigned sizes[4000];
  GstElement *pipe;
  const char *hdr;
  // As a film uses it: any picture is right, there may be sound, it jumps and it ends.
  int  film, seeks, refuseSeeks, eos, freeze, pauses, breaks, busy;
  unsigned room;                                    // bytes it holds of the picture, 0 = 400000
} Player;
// What reached the screen or the loudspeaker; `at` = when it was due on the pipeline's clock.
typedef struct { GstClockTime pts, at; gint64 mono; unsigned hash, size; int sound; } Shown;
typedef struct { int n; Shown e[40000]; } Screen;
static inline unsigned pretend_hash(const void *d, size_t n) {
  const unsigned char *p = (const unsigned char *)d;
  unsigned h = 2166136261u;
  for (size_t i = 0; i < n; i++) h = (h ^ p[i]) * 16777619u;
  return h;
}

#ifdef PF_LIB
#include <gst/base/gstbasesink.h>
extern "C" { Screen pretend_screen; GstElement *pretend_pf_pipeline(int sound); }
typedef struct { GstBaseSink base; int sound; } Out;
typedef struct { GstBaseSinkClass base; } OutClass;
static GType out_get_type(void);
G_DEFINE_TYPE(Out, out, GST_TYPE_BASE_SINK)
static GstStaticPadTemplate TEMPLATE = GST_STATIC_PAD_TEMPLATE("sink", GST_PAD_SINK, GST_PAD_ALWAYS, GST_STATIC_CAPS_ANY);
static GstFlowReturn out_render(GstBaseSink *s, GstBuffer *b) {
  static GMutex m;
  GstMapInfo i;
  gst_buffer_map(b, &i, GST_MAP_READ);
  g_mutex_lock(&m);
  if (pretend_screen.n < 40000) {
    Shown *e = &pretend_screen.e[pretend_screen.n];
    e->pts = GST_BUFFER_PTS(b); e->at = gst_element_get_base_time(GST_ELEMENT(s)) + gst_segment_to_running_time(&s->segment, GST_FORMAT_TIME, GST_BUFFER_PTS(b));
    e->mono = g_get_monotonic_time(); e->hash = pretend_hash(i.data, i.size); e->size = (unsigned)i.size; e->sound = ((Out *)s)->sound;
    __sync_synchronize();
    pretend_screen.n++;
  }
  g_mutex_unlock(&m);
  gst_buffer_unmap(b, &i);
  return GST_FLOW_OK;
}
static void out_init(Out *s) { gst_base_sink_set_sync(GST_BASE_SINK(s), TRUE); }
static void out_class_init(OutClass *k) {
  gst_element_class_add_static_pad_template(GST_ELEMENT_CLASS(k), &TEMPLATE);
  gst_element_class_set_static_metadata(GST_ELEMENT_CLASS(k), "Pretend screen", "Sink/Video", "Notes what it shows", "tests");
  GST_BASE_SINK_CLASS(k)->render = out_render;
}
static gboolean anywhere(GstElement *e, guint64 at, gpointer u) { (void)e; (void)at; (void)u; return TRUE; }
GstElement *pretend_pf_pipeline(int sound) {
  GstElement *p = gst_pipeline_new("pretend");
  // Registered, as LG's is: the sound beside it finds the picture's sink by what its factory says.
  gst_element_register(NULL, "pretendscreen", GST_RANK_NONE, out_get_type());
  for (int k = 0; k <= sound; k++) {
    GstElement *src = gst_element_factory_make("appsrc", k ? "sound" : "video"), *out = gst_element_factory_make("pretendscreen", k ? "ear" : "eye");
    ((Out *)out)->sound = k;
    g_object_set(src, "format", GST_FORMAT_TIME, "max-bytes", (guint64)64 << 20, "stream-type", 1, NULL);   // it is counted in Feed
    g_signal_connect(src, "seek-data", G_CALLBACK(anywhere), NULL);
    gst_bin_add_many(GST_BIN(p), src, out, NULL);
    gst_element_link(src, out);
  }
  return p;
}
#endif

#ifdef PLAYER_LIB
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <unistd.h>
extern "C" GstElement *pretend_pf_pipeline(int sound);
extern "C" { Player pretend_player; }
#define P pretend_player

typedef void (*Heard)(int, long long, const char *, void *);
class StarfishMediaAPIs {
  Heard heard = nullptr; void *whose = nullptr; bool done = false, running = false, over = false; long long last = -1;
  std::thread t;
 public:
  __attribute__((noinline)) StarfishMediaAPIs(const char *name);
  __attribute__((noinline)) ~StarfishMediaAPIs();
  bool notifyForeground(); bool Load(const char *payload, Heard cb, void *ctx); bool isLoadCompleted();
  bool Play(); bool Pause(); bool Unload(); std::string Feed(const char *json);
  bool Seek(const char *ms); bool pushEOS();
};
static bool toEach(gboolean (*what)(GstElement *)) {
  static const char *const NAME[2] = { "video", "sound" };
  for (int k = 0; k < 2; k++) if (GstElement *e = gst_bin_get_by_name(GST_BIN(P.pipe), NAME[k])) { what(e); gst_object_unref(e); }
  return true;
}
StarfishMediaAPIs::StarfishMediaAPIs(const char *name) { P.made++; if (name) P.made += 100; }
StarfishMediaAPIs::~StarfishMediaAPIs() { P.unmade++; }
bool StarfishMediaAPIs::notifyForeground() { P.foreground++; return true; }
bool StarfishMediaAPIs::Load(const char *payload, Heard cb, void *ctx) {
  P.loads++;
  snprintf(P.payload, sizeof P.payload, "%s", payload);
  if (P.refuse) return false;
  heard = cb; whose = ctx;
  P.pipe = pretend_pf_pipeline(!strstr(payload, "\"needAudio\":false") && P.film);
  gst_element_set_state(P.pipe, GST_STATE_PAUSED);
  t = std::thread([this] {
    usleep(60000);
    if (P.fails || P.busy) { if (P.busy) P.busy--; heard(18, 601, "Resource Allocation Error", whose); return; }
    if (P.never) return;
    done = true;
    heard(20, 0, "{\"mediaId\":\"x\"}", whose);
    while (!over) {
      gint64 at = 0;
      usleep(20000);
      if (!running) continue;
      if (P.hdr) heard(4, 0, (std::string("{\"video\":{\"hdrType\":\"") + P.hdr + "\"}}").c_str(), whose);
      if (P.breaks) { P.breaks = 0; heard(18, 500, "taken away", whose); }
      if (P.freeze) continue;
      { GstElement *eye = gst_bin_get_by_name(GST_BIN(P.pipe), "eye");
        if (gst_element_query_position(eye, GST_FORMAT_TIME, &at)) heard(0, at, nullptr, whose);
        gst_object_unref(eye); }
      { GstBus *b = gst_element_get_bus(P.pipe); GstMessage *m = gst_bus_pop_filtered(b, GST_MESSAGE_EOS);
        if (m) { heard(28, 0, "", whose); gst_message_unref(m); }
        gst_object_unref(b); }
    }
  });
  return true;
}
bool StarfishMediaAPIs::isLoadCompleted() { return done; }
bool StarfishMediaAPIs::Play() { P.plays++; running = true; return gst_element_set_state(P.pipe, GST_STATE_PLAYING) != GST_STATE_CHANGE_FAILURE; }
bool StarfishMediaAPIs::Pause() { P.pauses++; running = false; gst_element_set_state(P.pipe, GST_STATE_PAUSED); return true; }
bool StarfishMediaAPIs::Seek(const char *ms) {
  P.seeks++;
  if (P.refuseSeeks) return false;
  return gst_element_seek_simple(P.pipe, GST_FORMAT_TIME, GST_SEEK_FLAG_FLUSH, (gint64)atoll(ms) * 1000000);
}
bool StarfishMediaAPIs::pushEOS() {
  P.eos++;
  return toEach([](GstElement *e) -> gboolean { GstFlowReturn r; g_signal_emit_by_name(e, "end-of-stream", &r); return TRUE; });
}
bool StarfishMediaAPIs::Unload() {
  P.unloads++; over = true;
  if (!P.pipe) return false;   // it never loaded
  t.join();
  gst_element_set_state(P.pipe, GST_STATE_NULL);
  gst_object_unref(P.pipe);
  P.pipe = nullptr;
  heard(23, 0, "", whose);
  return true;
}
std::string StarfishMediaAPIs::Feed(const char *json) {
  void *at = nullptr; unsigned size = 0, kind = 0; long long pts = 0;
  guint64 level = 0;
  GstElement *src;
  GstBuffer *b;
  if (P.unloads >= P.loads) P.afterUnload++;
  if (sscanf(json, "{\"bufferAddr\":\"%p\",\"bufferSize\":%u,\"pts\":%lld,\"esData\":%u}", &at, &size, &pts, &kind) != 4 || !(kind == 1 || (kind == 2 && P.film))) return "Bad request";
  src = gst_bin_get_by_name(GST_BIN(P.pipe), kind == 1 ? "video" : "sound");
  if (!src) return "Bad request";
  g_object_get(src, "current-level-bytes", &level, NULL);
  if (level >= (P.room ? P.room : 400000u)) { P.full++; gst_object_unref(src); return "BufferFull"; }
  if (P.film) { P.fed++; if (pts < 0) P.wrongTime++; } else {
  if (memcmp(at, "\0\0\0\1\x46", 5)) P.wrongBytes++;    // each picture begins with its delimiter
  if (memmem(at, size, "\0\0\0\1\x7c\1", 6) == nullptr) P.wrongBytes++;   // and has the Dolby Vision data
  if ((pts - 300000000) % 40000000 || pts < 300000000) P.wrongTime++;
  if (P.fed < 4000) P.sizes[P.fed] = size;
  P.fed++; }
  b = gst_buffer_new_allocate(NULL, size, NULL);
  gst_buffer_fill(b, 0, at, size);
  GST_BUFFER_PTS(b) = (GstClockTime)pts;
  { GstFlowReturn flow; g_signal_emit_by_name(src, "push-buffer", b, &flow); gst_buffer_unref(b); }
  gst_object_unref(src);
  return "Ok";
}
#endif
