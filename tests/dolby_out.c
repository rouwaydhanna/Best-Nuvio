// See tests/dolby_out.sh.
#include <dlfcn.h>
#include <gst/base/gstbasesink.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "dolby_out.h"
#include "dolby_player.h"
#include "truehd_out.h"
#include "tv_bus.h"

static int failed;
#define OK(c, ...) do { int ok_ = !!(c); printf(ok_ ? "  ok    " : "  FAIL  "); printf(__VA_ARGS__); puts(""); if (!ok_) failed = 1; } while (0)

// --- the pretend audiosink: when each sound frame is rendered, against the picture's clock ---
typedef struct { GstBaseSink base; } FakeSink;
typedef struct { GstBaseSinkClass base; } FakeSinkClass;
G_DEFINE_TYPE(FakeSink, fake_sink, GST_TYPE_BASE_SINK)
static GstStaticPadTemplate TEMPLATE = GST_STATIC_PAD_TEMPLATE("sink", GST_PAD_SINK, GST_PAD_ALWAYS, GST_STATIC_CAPS("audio/x-raw"));
static volatile int frames, offFirst, offMost;
static GstClockTime firstPts;
static Player *pl;
static GstFlowReturn render(GstBaseSink *s, GstBuffer *b) {
  GstClock *clock = gst_element_get_clock(GST_ELEMENT(s));
  GstElement *pic = pl->pipe;
  if (!frames) firstPts = GST_BUFFER_PTS(b);
  if (clock && pic) {
    // Where the picture is, against what this frame of sound says it belongs to.
    const gint64 at = (gint64)(gst_clock_get_time(clock) - gst_element_get_base_time(pic)), off = (at - (gint64)GST_BUFFER_PTS(b)) / 1000000;
    if (!frames) offFirst = (int)off;
    if (llabs(off) > offMost) offMost = (int)llabs(off);
  }
  if (clock) gst_object_unref(clock);
  frames++;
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
static volatile int switches = 1;
static volatile gint64 connectedAt;
static const char *pictureMode = "dolbyHdrCinema";
int truehd_test_earc(long *is);
int truehd_test_call(const char *method, const char *load, char *dst, size_t size);
int truehd_test_earc(long *is) {
  const int on = switches && connectedAt && g_get_monotonic_time() - connectedAt > 400000;
  is[0] = 2; is[1] = on ? 6 : 7; is[2] = is[3] = 0; is[4] = !on;
  return 1;
}
int truehd_test_call(const char *method, const char *load, char *dst, size_t size) {
  (void)load;
  if (strstr(method, "UMI/connect")) connectedAt = g_get_monotonic_time();
  if (strstr(method, "UMI/disconnect")) connectedAt = 0;
  snprintf(dst, size, strstr(method, "getSoundOutput") ? "{\"returnValue\":true,\"soundOutput\":\"external_arc\"}" : "{\"returnValue\":true}");
  return 1;
}
TvBus *tv_bus_open(const char *as) { return (TvBus *)as; }
void tv_bus_close(TvBus *b) { (void)b; }
int tv_bus_ask(TvBus *b, const char *method, const char *load, char *reply, size_t size, int ms) {
  (void)b; (void)load; (void)ms;
  snprintf(reply, size, "{\"returnValue\":true,\"settings\":{\"pictureMode\":\"%s\"}}", strstr(method, "getSystemSettings") ? pictureMode : "");
  return 1;
}
int module_appsrc_push_event(void *source, void *event);
static const char *folder;
char *data_path(char *dst, unsigned size, const char *name);
char *data_path(char *dst, unsigned size, const char *name) { snprintf(dst, size, "%s/%s", folder, name); return dst; }

static int noteIs(const char *want) {
  char path[600], s[64] = "";
  FILE *f;
  data_path(path, sizeof path, "dolby-test.txt");
  if (!(f = fopen(path, "r"))) return !want;
  if (!fgets(s, sizeof s, f)) s[0] = 0;
  fclose(f);
  return want && !strcmp(s, want);
}
static int waitFor(int state, int ms) {
  for (int t = 0; t < ms; t += 5) { if (dolby_state() == state) return 1; usleep(5000); }
  return 0;
}
static int waitGone(void) {
  for (int t = 0; t < 6000; t += 5) { if (pl->unloads && pl->unmade && noteIs(NULL) && truehd_quiet()) return 1; usleep(5000); }
  return 0;
}
static void forget(void) {
  const char *hdr = pl->hdr;
  memset(pl, 0, sizeof *pl);
  pl->hdr = hdr;
  frames = offFirst = offMost = 0;
}

int main(int argc, char **argv) {
  DolbyTest t;
  char words[300];
  void *lib = dlopen("libplayerAPIs.so.1", RTLD_NOW);
  if (argc < 4 || !lib || !(pl = dlsym(lib, "pretend_player"))) { printf("no pretend player: %s\n", dlerror()); return 1; }
  folder = argv[3];
  gst_init(NULL, NULL);
  gst_element_register(NULL, "audiosink", GST_RANK_NONE, fake_sink_get_type());

  puts("what the TV calls it");
  OK(dolby_is("", "") == DVT_UNKNOWN, "nothing said, nothing known");
  OK(dolby_is("DolbyVision", "") == DVT_YES && dolby_is("", "dolbyHdrCinema") == DVT_YES, "either of the two says Dolby");
  OK(dolby_is("HDR10", "hdrCinema") == DVT_NO && dolby_is("", "hdrCinema") == DVT_NO, "HDR10");
  OK(dolby_is("DolbyVision", "hdrCinema") == DVT_UNKNOWN, "they do not agree");

  puts("picture and sound");
  pl->hdr = "DolbyVision";
  dolby_open(argv[1]); truehd_open(argv[2]);
  OK(waitFor(DVT_READY, 3000), "ready");
  for (int i = 0; i < 600 && truehd_state() != THD_READY; i++) usleep(5000);
  dolby_test(&t);
  OK(t.parts == DVT_YES && !t.cutShort, "the library is there");
  dolby_play("_Window_Id_7", 1);
  for (int i = 0; i < 400 && !dolby_place_due(); i++) usleep(5000);
  OK(!noteIs(NULL), "a note says where it is");
  OK(waitFor(DVT_PLAYING, 6000), "playing");
  OK(pl->made == 1 && pl->foreground == 1 && pl->loads == 1 && pl->plays == 1, "made without a name, loaded and played once");
  OK(strstr(pl->payload, "\"windowId\":\"_Window_Id_7\"") && strstr(pl->payload, "\"profileId\":8,") && strstr(pl->payload, "\"needAudio\":false"), "what it is told");
  { int open = 0, i; for (i = 0; pl->payload[i]; i++) open += (pl->payload[i] == '{' || pl->payload[i] == '[') - (pl->payload[i] == '}' || pl->payload[i] == ']');
    OK(!open, "every bracket closes"); }
  usleep(3500000);
  dolby_test(&t); dolby_facts(words, sizeof words);
  OK(t.dolby == DVT_YES && t.sound == DVT_YES, "it is Dolby Vision, with sound");
  OK(strstr(words, "DolbyVision") && strstr(words, "dolbyHdrCinema"), "in the TV's words (%s)", words);
  OK(!pl->wrongTime && !pl->wrongBytes && pl->fed >= 3 * 25 && pl->fed <= 7 * 25, "the pictures as in the file, a little ahead (%d)", pl->fed);
  OK(frames > 120 && firstPts == THD_LEAD_NS, "the sound begins with the clip (%d frames)", frames);
  OK(abs(offFirst) < 60 && offMost < 90, "and keeps time with the picture (first %d ms, most %d ms off)", offFirst, offMost);
  dolby_stop();
  OK(dolby_state() == DVT_READY, "stopped at once");
  OK(waitGone(), "all of it given back, and the note is gone");
  OK(pl->unloads == 1 && pl->unmade == 1 && !pl->afterUnload, "unloaded once, nothing fed after it");

  puts("the soundbar does not switch");
  switches = 0; forget();
  dolby_play("w", 1);
  OK(waitFor(DVT_PLAYING, 9000), "the picture plays all the same");
  usleep(200000);
  dolby_test(&t);
  OK(t.sound == DVT_NO && pl->plays == 1, "and says that there is no sound");
  dolby_stop(); OK(waitGone(), "given back");
  switches = 1;

  puts("the picture alone, in HDR10, twice around");
  pictureMode = "hdrCinema"; pl->hdr = "HDR10"; forget();
  dolby_play("w", 0);
  OK(waitFor(DVT_PLAYING, 3000), "playing");
  usleep(24000000);
  dolby_test(&t);
  OK(t.dolby == DVT_NO && t.sound == DVT_UNKNOWN && !frames, "HDR10, and no sound was asked for");
  OK(pl->fed > 560 && pl->fed < 700 && !pl->wrongTime && !pl->wrongBytes && pl->sizes[0] == pl->sizes[512] && pl->sizes[37] == pl->sizes[549], "it starts over (%d)", pl->fed);

  puts("closed while it plays, and opened again");
  dolby_close(); truehd_close();
  dolby_open(argv[1]); truehd_open(argv[2]);
  OK(waitFor(DVT_READY, 6000) && pl->unmade == 1, "ready, after the first had gone");

  puts("stopped before it has loaded");
  forget(); pl->never = 1;
  dolby_play("w", 0); usleep(200000); dolby_stop();
  OK(waitGone() && !pl->plays, "given back, never played");

  puts("the TV refuses");
  forget(); pl->fails = 1;
  dolby_play("w", 0);
  OK(waitFor(DVT_FAILED, 3000), "it says so");
  dolby_facts(words, sizeof words);
  OK(strstr(words, "601") && strstr(words, "refused"), "with the TV's number (%s)", words);
  OK(waitGone(), "given back");
  forget(); pl->refuse = 1;
  usleep(100000);
  dolby_play("w", 0);
  OK(waitFor(DVT_FAILED, 3000), "refused at once");
  dolby_close(); truehd_close();
  usleep(300000);

  puts("the app closed in the middle of it");
  { char path[600]; FILE *f = fopen(data_path(path, sizeof path, "dolby-test.txt"), "w"); fprintf(f, "load"); fclose(f); }
  dolby_open(argv[1]);
  OK(waitFor(DVT_READY, 6000), "ready");
  dolby_test(&t); dolby_facts(words, sizeof words);
  OK(t.cutShort && !strcmp(words, "load") && noteIs(NULL), "the card knows at which step");
  dolby_close();
  usleep(200000);
  puts(failed ? "FAILED" : "PASS");
  return failed;
}
