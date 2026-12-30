// A pretend libplayerAPIs.so.1 and the libpf under it, for tests/dolby_out.sh: the parts of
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
} Player;

#ifdef PF_LIB
extern "C" GstElement *pretend_pf_pipeline(void);
GstElement *pretend_pf_pipeline(void) {
  GstElement *p = gst_pipeline_new("pretend"), *src = gst_element_factory_make("appsrc", "video"), *out = gst_element_factory_make("fakesink", "out");
  g_object_set(src, "format", GST_FORMAT_TIME, "max-bytes", (guint64)400000, NULL);
  g_object_set(out, "sync", TRUE, NULL);
  gst_bin_add_many(GST_BIN(p), src, out, NULL);
  gst_element_link(src, out);
  return p;
}
#endif

#ifdef PLAYER_LIB
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>
#include <unistd.h>
extern "C" GstElement *pretend_pf_pipeline(void);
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
};
StarfishMediaAPIs::StarfishMediaAPIs(const char *name) { P.made++; if (name) P.made += 100; }
StarfishMediaAPIs::~StarfishMediaAPIs() { P.unmade++; }
bool StarfishMediaAPIs::notifyForeground() { P.foreground++; return true; }
bool StarfishMediaAPIs::Load(const char *payload, Heard cb, void *ctx) {
  P.loads++;
  snprintf(P.payload, sizeof P.payload, "%s", payload);
  if (P.refuse) return false;
  heard = cb; whose = ctx;
  P.pipe = pretend_pf_pipeline();
  gst_element_set_state(P.pipe, GST_STATE_PAUSED);
  t = std::thread([this] {
    usleep(60000);
    if (P.fails) { heard(18, 601, "Resource Allocation Error", whose); return; }
    if (P.never) return;
    done = true;
    heard(20, 0, "{\"mediaId\":\"x\"}", whose);
    while (!over) {
      gint64 at = 0;
      usleep(20000);
      if (!running) continue;
      if (P.hdr) heard(4, 0, (std::string("{\"video\":{\"hdrType\":\"") + P.hdr + "\"}}").c_str(), whose);
      if (gst_element_query_position(P.pipe, GST_FORMAT_TIME, &at)) heard(0, at, nullptr, whose);
    }
  });
  return true;
}
bool StarfishMediaAPIs::isLoadCompleted() { return done; }
bool StarfishMediaAPIs::Play() { P.plays++; running = true; return gst_element_set_state(P.pipe, GST_STATE_PLAYING) != GST_STATE_CHANGE_FAILURE; }
bool StarfishMediaAPIs::Pause() { return true; }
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
  if (P.unloads) P.afterUnload++;
  if (sscanf(json, "{\"bufferAddr\":\"%p\",\"bufferSize\":%u,\"pts\":%lld,\"esData\":%u}", &at, &size, &pts, &kind) != 4 || kind != 1) return "Bad request";
  src = gst_bin_get_by_name(GST_BIN(P.pipe), "video");
  g_object_get(src, "current-level-bytes", &level, NULL);
  if (level >= 400000) { P.full++; gst_object_unref(src); return "BufferFull"; }
  if (memcmp(at, "\0\0\0\1\x46", 5)) P.wrongBytes++;    // each picture begins with its delimiter
  if (memmem(at, size, "\0\0\0\1\x7c\1", 6) == nullptr) P.wrongBytes++;   // and has the Dolby Vision data
  if ((pts - 300000000) % 40000000 || pts < 300000000) P.wrongTime++;
  if (P.fed < 4000) P.sizes[P.fed] = size;
  P.fed++;
  b = gst_buffer_new_allocate(NULL, size, NULL);
  gst_buffer_fill(b, 0, at, size);
  GST_BUFFER_PTS(b) = (GstClockTime)pts;
  { GstFlowReturn flow; g_signal_emit_by_name(src, "push-buffer", b, &flow); gst_buffer_unref(b); }
  gst_object_unref(src);
  return "Ok";
}
#endif
