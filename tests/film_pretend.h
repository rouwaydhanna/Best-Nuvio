// What a film player finds on this machine instead of a TV, for tests/film_out.c and
// tests/film_tv.c: an audiosink that notes what is heard when, the TV's services, a folder.
// The pretend LG player is dolby_player.h.
#include <dlfcn.h>
#include <gst/base/gstbasesink.h>
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "dolby_player.h"
#include "film_mat.h"
#include "film_nal.h"
#include "film_out.h"
#include "tv_bus.h"

static int faults;
#define OK(c, ...) do { int ok_ = !!(c); printf(ok_ ? "  ok    " : "  FAIL  "); printf(__VA_ARGS__); puts(""); fflush(stdout); if (!ok_) faults = 1; } while (0)

static Player *pl;
static Screen *screen;

// --- the pretend audiosink: which burst was heard when, on the clock it shares with the picture ---
typedef struct { GstBaseSink base; } FakeSink;
typedef struct { GstBaseSinkClass base; } FakeSinkClass;
G_DEFINE_TYPE(FakeSink, fake_sink, GST_TYPE_BASE_SINK)
static GstStaticPadTemplate TEMPLATE = GST_STATIC_PAD_TEMPLATE("sink", GST_PAD_SINK, GST_PAD_ALWAYS, GST_STATIC_CAPS("audio/x-raw"));
typedef struct { gint64 content, at; int mute; } Heard1;     // `content`: which moment of the film a unit in it is from
static Heard1 ears[20000];
static volatile int nHeard;
typedef struct { unsigned hash; gint64 ns; } Know;
static Know pictures[20000], units[60000], frames[20000];
static int nPictures, nUnits, nFrames;
static gint64 know(const Know *k, int n, unsigned hash) { for (int i = 0; i < n; i++) if (k[i].hash == hash) return k[i].ns; return -1; }

static GstFlowReturn render(GstBaseSink *s, GstBuffer *b) {
  GstMapInfo m;
  gst_buffer_map(b, &m, GST_MAP_READ);
  if (nHeard < 20000) {
    Heard1 *h = &ears[nHeard];
    const gint64 base = (gint64)gst_element_get_base_time(GST_ELEMENT(s));
    h->content = -1;
    h->mute = m.size > 100 && !m.data[0] && !m.data[8] && !m.data[9];
    for (size_t o = 12; o + 200 < m.size; o += 2)
      if (m.data[o] == 0xf8 && m.data[o + 1] == 0x72 && m.data[o + 2] == 0x6f && m.data[o + 3] == 0xba) {
        const gint64 ns = know(units, nUnits, pretend_hash(m.data + o - 4, 200));
        if (ns >= 0) { h->content = ns; h->at = base + (gint64)GST_BUFFER_PTS(b) + (gint64)o * 20000000 / MAT_BURST; break; }
      }
    nHeard++;
  }
  gst_buffer_unmap(b, &m);
  return GST_FLOW_OK;
}
static void setProp(GObject *o, guint id, const GValue *v, GParamSpec *p) { (void)o; (void)p; (void)id; (void)v; }
static void getProp(GObject *o, guint id, GValue *v, GParamSpec *p) { (void)o; (void)p; (void)id; (void)v; }
static void fake_sink_init(FakeSink *s) { gst_base_sink_set_sync(GST_BASE_SINK(s), TRUE); }
static void fake_sink_class_init(FakeSinkClass *k) {
  static const char *const NAME[] = { "mixer", "lipsync", "pcm-multi-ch", "pcm-bypass" };
  GObjectClass *o = G_OBJECT_CLASS(k);
  o->set_property = setProp; o->get_property = getProp;
  for (guint i = 0; i < 4; i++) g_object_class_install_property(o, i + 1, g_param_spec_boolean(NAME[i], "", "", FALSE, G_PARAM_READWRITE));
  g_object_class_install_property(o, 5, g_param_spec_int("index", "", "", 0, 9, 0, G_PARAM_READWRITE));
  gst_element_class_add_static_pad_template(GST_ELEMENT_CLASS(k), &TEMPLATE);
  gst_element_class_set_static_metadata(GST_ELEMENT_CLASS(k), "Pretend sink", "Sink/Audio", "Tells the time", "tests");
  GST_BASE_SINK_CLASS(k)->render = render;
}

// --- the pretend services ---
static volatile int switches = 1, speakers, registers, unregisters;
static volatile gint64 connectedAt;
static char attribute[800];
int truehd_test_earc(long *is);
int truehd_test_call(const char *method, const char *load, char *dst, size_t size);
int truehd_test_earc(long *is) {
  const int on = switches && connectedAt && g_get_monotonic_time() - connectedAt > 700000;
  is[0] = 2; is[1] = on ? 6 : 7; is[2] = is[3] = 0; is[4] = !on;
  return 1;
}
int truehd_test_call(const char *method, const char *load, char *dst, size_t size) {
  if (strstr(method, "UMI/register")) registers++;
  if (strstr(method, "UMI/unregister")) unregisters++;
  if (strstr(method, "setQualityAttribute")) snprintf(attribute, sizeof attribute, "%s", load);
  if (strstr(method, "UMI/connect")) connectedAt = g_get_monotonic_time();
  if (strstr(method, "UMI/disconnect")) connectedAt = 0;
  snprintf(dst, size, strstr(method, "getSoundOutput") ? "{\"returnValue\":true,\"soundOutput\":\"%s\"}" : "{\"returnValue\":true}", speakers ? "tv_speaker" : "external_arc");
  return 1;
}
TvBus *tv_bus_open(const char *as) { return (TvBus *)as; }
void tv_bus_close(TvBus *b) { (void)b; }
int tv_bus_ask(TvBus *b, const char *method, const char *load, char *reply, size_t size, int ms) {
  (void)b; (void)load; (void)ms; (void)method;
  snprintf(reply, size, "{\"returnValue\":true,\"settings\":{\"pictureMode\":\"dolbyHdrCinema\"}}");
  return 1;
}
int module_appsrc_push_event(void *source, void *event);
static const char *folder, *base;
char *data_path(char *dst, unsigned size, const char *name);
char *data_path(char *dst, unsigned size, const char *name) { snprintf(dst, size, "%s/%s", folder, name); return dst; }
static int noteNow(void) {
  char path[600];
  int n = 0;
  FILE *f = fopen(data_path(path, sizeof path, "film-start.txt"), "r");
  if (f) { if (fscanf(f, "%d", &n) != 1) n = -1; fclose(f); }
  return n;
}

// 1 = LG's library is open and the film player may be used; it opens on a thread of its own.
static int canNow(void) { for (int i = 0; i < 400; i++) { if (film_can()) return 1; if (film_cut_short()) return 0; usleep(5000); } return 0; }

static int pretend_begin(const char *url, const char *dir) {
  void *lib = dlopen("libplayerAPIs.so.1", RTLD_NOW);
  if (!lib || !(pl = dlsym(lib, "pretend_player")) || !(screen = dlsym(lib, "pretend_screen"))) { printf("no pretend player: %s\n", dlerror()); return 0; }
  base = url; folder = dir;
  gst_init(NULL, NULL);
  gst_element_register(NULL, "audiosink", GST_RANK_NONE, fake_sink_get_type());
  return 1;
}
