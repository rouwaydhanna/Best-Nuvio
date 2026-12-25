// The whole way out of src/truehd_out.c on a real GStreamer, with a pretend `audiosink`
// that keeps what LG's would get, and a pretend audio service. See tests/truehd_out.sh.
#include <gst/gst.h>
#include <gst/base/gstbasesink.h>
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <zlib.h>
#include "truehd_out.h"

#define FRAME 61440
#define FRAMES 1024
static unsigned char *clip;
static int failed;
#define OK(c, ...) do { int ok_ = !!(c); printf(ok_ ? "  ok    " : "  FAIL  "); printf(__VA_ARGS__); puts(""); if (!ok_) failed = 1; } while (0)

// --- the pretend audiosink ---
typedef struct { GstBaseSink base; } FakeSink;
typedef struct { GstBaseSinkClass base; } FakeSinkClass;
G_DEFINE_TYPE(FakeSink, fake_sink, GST_TYPE_BASE_SINK)
static GstStaticPadTemplate TEMPLATE = GST_STATIC_PAD_TEMPLATE("sink", GST_PAD_SINK, GST_PAD_ALWAYS, GST_STATIC_CAPS("audio/x-raw"));
enum { P_MIXER = 1, P_INDEX, P_LIPSYNC, P_MULTI, P_BYPASS };
static volatile int multi, frames, sound, silence, wrong, badTime, badSize, seams, multiAt[3], hurry;
static GstClockTime lastPts;
static char caps[600];

static void setProp(GObject *o, guint id, const GValue *v, GParamSpec *p) { (void)o; (void)p; if (id == P_MULTI) multi = g_value_get_boolean(v); }
static void getProp(GObject *o, guint id, GValue *v, GParamSpec *p) { (void)o; (void)p; if (id == P_MULTI) g_value_set_boolean(v, multi); }
static gboolean setCaps(GstBaseSink *s, GstCaps *c) {
  char *t = gst_caps_to_string(c); (void)s; snprintf(caps, sizeof caps, "%s", t); g_free(t); return TRUE;
}
static GstFlowReturn render(GstBaseSink *s, GstBuffer *b) {
  GstMapInfo m;
  const unsigned char *want = clip + (size_t)(frames % FRAMES) * FRAME;
  (void)s;
  gst_buffer_map(b, &m, GST_MAP_READ);
  if (m.size != FRAME) badSize++;
  else if (!memcmp(m.data, want, FRAME)) { sound++; if (frames && frames % FRAMES == 0) seams++; }
  else { size_t i = 0; while (i < m.size && !m.data[i]) i++; if (i == m.size) silence++; else wrong++; }
  gst_buffer_unmap(b, &m);
  if (frames && GST_BUFFER_PTS(b) != lastPts + 20 * GST_MSECOND) badTime++;
  lastPts = GST_BUFFER_PTS(b);
  if (frames < 3) multiAt[frames] = multi;
  frames++;
  return GST_FLOW_OK;
}
static void fake_sink_init(FakeSink *s) { gst_base_sink_set_sync(GST_BASE_SINK(s), !hurry); }
static void fake_sink_class_init(FakeSinkClass *k) {
  GObjectClass *o = G_OBJECT_CLASS(k);
  o->set_property = setProp; o->get_property = getProp;
  g_object_class_install_property(o, P_MIXER, g_param_spec_boolean("mixer", "", "", FALSE, G_PARAM_READWRITE));
  g_object_class_install_property(o, P_INDEX, g_param_spec_int("index", "", "", 0, 9, 0, G_PARAM_READWRITE));
  g_object_class_install_property(o, P_LIPSYNC, g_param_spec_boolean("lipsync", "", "", FALSE, G_PARAM_READWRITE));
  g_object_class_install_property(o, P_MULTI, g_param_spec_boolean("pcm-multi-ch", "", "", FALSE, G_PARAM_READWRITE));
  g_object_class_install_property(o, P_BYPASS, g_param_spec_boolean("pcm-bypass", "", "", FALSE, G_PARAM_READWRITE));
  gst_element_class_add_static_pad_template(GST_ELEMENT_CLASS(k), &TEMPLATE);
  gst_element_class_set_static_metadata(GST_ELEMENT_CLASS(k), "Pretend sink", "Sink/Audio", "Keeps what it gets", "tests");
  GST_BASE_SINK_CLASS(k)->render = render;
  GST_BASE_SINK_CLASS(k)->set_caps = setCaps;
}

// --- the pretend service and eARC output ---
static char  calls[4096], ids[8][64];
static volatile int nIds, switches = 1, back, codec = 6;
static volatile gint64 connectedAt;
int truehd_test_earc(long *is);
int truehd_test_call(const char *method, const char *load, char *dst, size_t size);
int truehd_test_earc(long *is) {
  const int on = !back && switches && connectedAt && g_get_monotonic_time() - connectedAt > 300000;
  is[0] = 2; is[1] = on ? codec : 7; is[2] = is[3] = 0; is[4] = !on;
  return 1;
}
int truehd_test_call(const char *method, const char *load, char *dst, size_t size) {
  const char *id = strstr(load, "\"pipelineId\":\"");
  strncat(calls, method, sizeof calls - strlen(calls) - 2); strcat(calls, " ");
  if (strstr(method, "UMI/connect")) connectedAt = g_get_monotonic_time();
  if (strstr(method, "UMI/disconnect")) connectedAt = 0;
  if (id && nIds < 8) sscanf(id + 14, "%63[0-9a-f]", ids[nIds++]);
  snprintf(dst, size, strstr(method, "getSoundOutput") ? "{\"returnValue\":true,\"soundOutput\":\"external_arc\"}" :
    strstr(method, "getARCState") ? "{\"returnValue\":true,\"arcActivation\":\"eARC\",\"advancedEarcCapability\":[{\"audioCodingType\":\"MAT2PCM\"}]}" :
    strstr(method, "getSystemSettings") ? "{\"returnValue\":true,\"settings\":{\"soundOutputDigital\":\"passThrough\"}}" : "{\"returnValue\":true}");
  return 1;
}

// --- LG's format notice: tests/truehd_out.sh builds these two as libraries of their own ---
#include "truehd_event.h"
static int notice(int lfe, int channels, Event *e) {
  *e = (Event){ .lfe = lfe, .rate = 192000, .channels = channels, .dataRate = 7, .acmod = 0 };
  return pretend_sink_says(&pretend_sink_says, e);
}

static int waitFor(int state, int ms) {
  for (int t = 0; t < ms; t += 5) { if (truehd_state() == state) return 1; usleep(5000); }
  return 0;
}
static void forget(void) {
  frames = sound = silence = wrong = badTime = badSize = seams = nIds = 0; calls[0] = 0; caps[0] = 0; multi = -1;
}
static void ended(const char *why) {
  for (int t = 0; t < 2000 && !strstr(calls, "UMI/unregister"); t += 5) usleep(5000);
  OK(strstr(calls, "UMI/disconnect service.audio/UMI/unregister") != NULL, "%s: the stream says goodbye", why);
}

int main(int argc, char **argv) {
  TruehdTv tv;
  gzFile f = gzopen(argc > 1 ? argv[1] : "", "rb");
  float a, b;
  clip = malloc((size_t)FRAMES * FRAME);
  if (!f || gzread(f, clip, (unsigned)FRAMES * FRAME) != FRAMES * FRAME) { puts("no clip"); return 1; }
  gzclose(f);
  { static const unsigned char START[8] = { 0xf8, 0x72, 0x4e, 0x1f, 0x00, 0x16, 0xef, 0xf0 };
    int good = 0;
    for (int i = 0; i < FRAMES; i++) good += !memcmp(clip + (size_t)i * FRAME, START, 8);
    OK(good == FRAMES, "every burst of the clip begins as on the wire, high byte first (%d of %d)", good, FRAMES); }
  gst_init(NULL, NULL);
  gst_element_register(NULL, "audiosink", GST_RANK_NONE, fake_sink_get_type());

  puts("what the services answer");
  { TruehdTv t = { -1, -1, -1, -1, -1, -1 };
    truehd_read_output("{\"returnValue\":true}", &t);
    truehd_read_arc("{\"returnValue\":true}", &t);
    truehd_read_digital("not json", &t);
    OK(t.soundbar == THD_UNKNOWN && t.earc == THD_UNKNOWN && t.takes == THD_UNKNOWN && t.passThrough == THD_UNKNOWN, "nothing said, nothing known");
    truehd_read_output("{\"returnValue\":true,\"soundOutput\":\"tv_speaker\"}", &t);
    OK(t.soundbar == THD_NO, "the TV's speakers");
    truehd_read_output("{\"soundOutput\":\"tv_speaker_optical_arc\"}", &t);
    OK(t.soundbar == THD_NO, "a bar together with the TV's speakers");
    truehd_read_output("{\"soundOutput\":\"external_arc_sound_alive\"}", &t);
    OK(t.soundbar == THD_YES, "LG's own names for a bar");
    truehd_read_arc("{\"arcActivation\":\"ARC\",\"advancedEarcCapability\":[{\"audioCodingType\":\"DD+\",\"hexSAD\":\"570603\"},{\"audioCodingType\":\"PCM\"}]}", &t);
    OK(t.earc == THD_NO && t.takes == THD_NO, "a bar on plain ARC, without TrueHD");
    truehd_read_arc("{\"arcActivation\":\"eARC\",\"advancedEarcCapability\":[{\"audioCodingType\":\"DD\"},{\"audioCodingType\":\"TrueHD\"}]}", &t);
    OK(t.earc == THD_YES && t.takes == THD_YES, "one on eARC, with it");
    truehd_read_digital("{\"settings\":{\"soundOutputDigital\":\"auto\"}}", &t);
    OK(t.passThrough == THD_NO, "Digital Sound Output on Auto"); }

  puts("the check");
  truehd_open(argv[1]);
  OK(waitFor(THD_READY, 3000), "ready");
  truehd_tv(&tv);
  OK(tv.parts == 1 && tv.soundbar == 1 && tv.earc == 1 && tv.takes == 1 && tv.passThrough == 1, "what the TV said");
  if (failed) return 1;

  puts("it plays");
  forget();
  truehd_play();
  OK(truehd_state() == THD_STARTING, "starting at once");
  OK(waitFor(THD_PLAYING, 3000), "playing");
  { Event e;
    int r = notice(1, 8, &e);
    OK(r == 4242 && e.arrived == 1 && e.source == (void *)&pretend_sink_says, "the notice reaches LG's own function, and its answer comes back (%d)", r);
    OK(e.lfe == 0 && e.dataRate == 192000 && e.acmod == 3, "corrected while the clip plays");
    notice(0, 8, &e);
    OK(e.arrived == 1 && e.dataRate == 7 && e.acmod == 0, "one without LG's flag goes through as it came"); }
  usleep(1500000);
  { gint64 t = g_get_monotonic_time();
    float took;
    a = truehd_at(); usleep(300000); b = truehd_at();
    took = (float)(g_get_monotonic_time() - t) / 1e6f;
    OK(a > 0.2f && fabsf(b - a - took) < 0.15f, "the place in the clip moves on with the clock (%.2f, %.2f)", a, b); }
  OK(sound > 20 && !wrong && !badSize && !badTime, "every frame as it is in the file, 20 ms apart (%d, wrong %d, times %d)", sound, wrong, badTime);
  { char words[200];
    truehd_tv(&tv); truehd_facts(words, sizeof words);
    OK(tv.sends == 1 && strstr(words, "external_arc") && strstr(words, "passThrough") && strstr(words, "eARC 2 6 0 0 0"),
       "the card has the TV's own words (%s)", words); }
  OK(silence <= 1 && multiAt[0] == 0 && multiAt[1] == 1, "pcm-multi-ch off for the first buffer, on from the second");
  OK(strstr(calls, "service.audio/UMI/register service.audio/tv/setQualityAttribute service.audio/UMI/connect") == calls, "register, attribute, connect");
  OK(strstr(caps, "codec-str=(string)mat") && strstr(caps, "rate=(int)192000") && strstr(caps, "channels=(int)8") &&
     strstr(caps, "es=(boolean)true"), "the format the sink is told");
  OK(nIds == 3 && strlen(ids[0]) == 31 && !strcmp(ids[0], ids[1]) && !strcmp(ids[1], ids[2]), "one id of 31 digits (%s)", ids[0]);
  truehd_stop();
  OK(truehd_state() == THD_READY && truehd_at() < 0, "stopped at once");
  ended("stopped");
  a = (float)frames; usleep(200000);
  OK((float)frames == a, "nothing more reaches the sink");
  { Event e;
    OK(notice(1, 8, &e) == 4242 && e.arrived == 1 && e.lfe == 1 && e.dataRate == 7, "a notice after it goes through as it came"); }

  puts("the TV calls it something else");
  usleep(100000);
  codec = 1; forget(); truehd_play();
  OK(waitFor(THD_PLAYING, 3000), "playing");
  truehd_tv(&tv);
  OK(tv.sends == 0, "and the card can say so");
  truehd_stop(); ended("something else"); codec = 6;

  puts("the TV goes back to mixing");
  usleep(100000);
  forget(); truehd_play();
  OK(waitFor(THD_PLAYING, 3000), "playing");
  usleep(500000);
  back = 1;
  OK(waitFor(THD_MIXED, 4000), "it says so");
  OK(silence > 5 && !wrong, "and was silent from then on (%d silent)", silence);
  ended("mixed"); back = 0;

  puts("the TV never switches");
  usleep(100000);
  switches = 0; forget(); truehd_play();
  OK(waitFor(THD_MIXED, 5000), "it says so");
  OK(!wrong && sound <= 1 && frames <= 1, "nothing was played (%d frames)", frames);
  ended("never switched"); switches = 1;

  puts("closed while it plays, and opened again");
  usleep(100000);
  forget(); truehd_play();
  OK(waitFor(THD_PLAYING, 3000), "playing");
  truehd_close();
  OK(truehd_state() == THD_OFF, "closed at once");
  truehd_open(argv[1]);
  OK(waitFor(THD_READY, 5000), "ready again");
  OK(strstr(calls, "UMI/unregister service.audio/getSoundOutput") != NULL, "only after the first stream had gone");

  puts("a clip that is not there");
  truehd_close(); truehd_open("/nowhere.gz"); waitFor(THD_READY, 3000);
  forget(); truehd_play();
  OK(waitFor(THD_FAILED, 3000), "it says so");

  puts("around the seam");
  hurry = 1;
  truehd_close(); truehd_open(argv[1]); waitFor(THD_READY, 3000);
  forget(); truehd_play();
  for (int t = 0; t < 20000 && frames < 2 * FRAMES + 50; t += 10) usleep(10000);
  OK(frames >= 2 * FRAMES + 50 && seams == 2 && !wrong && !badTime, "twice around, frame after frame (%d, wrong %d)", frames, wrong);
  truehd_close();
  ended("closed");
  usleep(100000);
  puts(failed ? "FAILED" : "PASS");
  return failed;
}
