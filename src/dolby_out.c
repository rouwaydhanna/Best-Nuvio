// See dolby_out.h.
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "dolby_out.h"
#include "truehd_out.h"
#include "app_id.h"
#include "data.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define SAY(...) do { printf("[dolby] " __VA_ARGS__); putchar('\n'); fflush(stdout); } while (0)

int dolby_is(const char *hdr, const char *mode) {
  const int player = !hdr[0] ? DVT_UNKNOWN : strcasestr(hdr, "dolby") != NULL;
  const int picture = !mode[0] ? DVT_UNKNOWN : !strncasecmp(mode, "dolby", 5);
  if (player == DVT_UNKNOWN) return picture;
  if (picture == DVT_UNKNOWN || picture == player) return player;
  return DVT_UNKNOWN;   // they do not agree: the viewer's eyes decide
}

// --- what the card sees -----------------------------------------------------------------

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;   // everything in this block
static int       state, wants, wantsSound, placeDue;
static DolbyTest found;
static unsigned  turn;        // of the card: a thread whose turn has passed only cleans up
static char      file[512], window[64], facts[200];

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
static void tell(unsigned my, int s) {
  pthread_mutex_lock(&lock);
  if (my == turn && (wants || s < DVT_STARTING)) {
    state = s;
    if (s == DVT_FAILED) wants = 0;
  }
  pthread_mutex_unlock(&lock);
}

static void *work(void *arg);

void dolby_open(const char *clip) {
  pthread_t t;
  pthread_mutex_lock(&lock);
  turn++; wants = placeDue = 0; state = DVT_CHECKING; facts[0] = 0;
  found = (DolbyTest){ DVT_UNKNOWN, DVT_UNKNOWN, DVT_UNKNOWN, 0 };
  snprintf(file, sizeof file, "%s", clip);
  if (pthread_create(&t, NULL, work, (void *)(size_t)turn)) state = DVT_FAILED;
  else pthread_detach(t);
  pthread_mutex_unlock(&lock);
}
void dolby_play(const char *win, int withSound) {
  pthread_mutex_lock(&lock);
  if (state == DVT_READY || state == DVT_FAILED) {
    snprintf(window, sizeof window, "%s", win);
    found.dolby = found.sound = DVT_UNKNOWN; found.cutShort = 0;
    facts[0] = 0;
    wants = 1; wantsSound = withSound; placeDue = 0; state = DVT_STARTING;
  }
  pthread_mutex_unlock(&lock);
}
void dolby_stop(void) {
  pthread_mutex_lock(&lock);
  if (state >= DVT_STARTING) { wants = 0; state = DVT_READY; }
  pthread_mutex_unlock(&lock);
}
void dolby_close(void) {
  pthread_mutex_lock(&lock);
  if (state != DVT_OFF) { turn++; wants = 0; state = DVT_OFF; }
  pthread_mutex_unlock(&lock);
}
int dolby_state(void) {
  int r;
  pthread_mutex_lock(&lock); r = state; pthread_mutex_unlock(&lock);
  return r;
}
int dolby_place_due(void) {
  int r;
  pthread_mutex_lock(&lock); r = placeDue; placeDue = 0; pthread_mutex_unlock(&lock);
  return r;
}
void dolby_test(DolbyTest *out) {
  pthread_mutex_lock(&lock); *out = found; pthread_mutex_unlock(&lock);
}
void dolby_facts(char *dst, size_t size) {
  pthread_mutex_lock(&lock); snprintf(dst, size, "%s", facts); pthread_mutex_unlock(&lock);
}

#if defined(__linux__) && !defined(__EMSCRIPTEN__) && (!defined(NV_MAC_VIDEO) || defined(NV_DOLBY_TEST))
// --- the TV -----------------------------------------------------------------------------
#include "js.h"
#include "starfish.h"
#include "tv_bus.h"
#include <stdint.h>
#include <time.h>
#include <unistd.h>

#define FPS       25
#define FRAME_NS  (1000000000ll / FPS)
#define AHEAD_MS  1600                   // Kodi feeds as far ahead
#define DOT       "  \xC2\xB7  "

static int64_t now_ms(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}
static void nap(int ms) { usleep((useconds_t)ms * 1000u); }

// ---- the note ----
//
// LG's library can end the whole program without a crash to report (starfish.h). So the
// step it is at stands in a file until the test is over, and the card says so next time.
static void note(const char *step) {
  char path[600];
  FILE *f;
  if (!data_path(path, sizeof path, "dolby-test.txt")) return;
  if (!step) { remove(path); return; }
  SAY("%s", step);
  if ((f = fopen(path, "w"))) { fprintf(f, "%s", step); fclose(f); }
}
static int noteLeft(char *step, int size) {
  char path[600];
  FILE *f;
  step[0] = 0;
  if (!data_path(path, sizeof path, "dolby-test.txt") || !(f = fopen(path, "r"))) return 0;
  if (!fgets(step, size, f)) step[0] = 0;
  fclose(f);
  remove(path);
  return step[0] != 0;
}

// ---- the clip ----

static struct { unsigned char *all; int n; struct { const unsigned char *data; unsigned size, shown; } *at; } C;

static unsigned u32(const unsigned char *p) { return p[0] | (unsigned)p[1] << 8 | (unsigned)p[2] << 16 | (unsigned)p[3] << 24; }

static void clipFree(void) { free(C.all); free(C.at); memset(&C, 0, sizeof C); }
static int clipRead(const char *path) {
  FILE *f = fopen(path, "rb");
  long size = 0, p = 8;
  int i;
  clipFree();
  if (f && !fseek(f, 0, SEEK_END) && (size = ftell(f)) > 8 && size < 64l << 20 && (C.all = malloc((size_t)size))) {
    rewind(f);
    if (fread(C.all, 1, (size_t)size, f) != (size_t)size) size = 0;
  }
  if (f) fclose(f);
  if (!C.all || size <= 8 || memcmp(C.all, "RFV1", 4)) return 0;
  C.n = (int)u32(C.all + 4);
  if (C.n < 1 || C.n > 100000 || !(C.at = calloc((size_t)C.n, sizeof *C.at))) return 0;
  for (i = 0; i < C.n; i++) {
    if (p + 8 > size) return 0;
    C.at[i].size = u32(C.all + p); C.at[i].shown = u32(C.all + p + 4); C.at[i].data = C.all + p + 8;
    if ((long)C.at[i].size > size - p - 8) return 0;
    p += 8 + (long)C.at[i].size;
  }
  return 1;
}

// ---- a run ----

// As Kodi asks for it. "H265" also for Dolby Vision; DolbyHdrInfo is what makes it that:
// profile 8 in one layer, not encrypted, the number as a number. 8 MB may wait inside.
static const char PAYLOAD[] =
  "{\"args\":[{\"mediaTransportType\":\"BUFFERSTREAM\",\"option\":{\"appId\":\"" NV_APP_ID "\",\"windowId\":\"%s\","
  "\"needAudio\":false,\"seekMode\":\"keep-rate\",\"useDroppedFrameEvent\":true,"
  "\"transmission\":{\"contentsType\":\"LIVE\",\"trickType\":\"client-side\"},"
  "\"adaptiveStreaming\":{\"adaptiveResolution\":true,\"maxWidth\":3840,\"maxHeight\":2160,\"maxFrameRate\":60},"
  "\"externalStreamingInfo\":{\"contents\":{\"codec\":{\"video\":\"H265\"},\"format\":\"RAW\",\"provider\":\"" NV_APP_ID "\","
  "\"DolbyHdrInfo\":{\"encryptionType\":\"clear\",\"profileId\":8,\"trackType\":\"single\"},"
  "\"esInfo\":{\"pauseAtDecodeTime\":true,\"seperatedPTS\":true,\"ptsToDecode\":0,\"videoWidth\":3840,\"videoHeight\":2160,"
  "\"videoFpsValue\":25,\"videoFpsScale\":1}},"
  "\"streamQualityInfo\":true,\"streamQualityInfoNonFlushable\":true,\"streamQualityInfoCorruptedFrame\":true,"
  "\"bufferingCtrInfo\":{\"preBufferByte\":0,\"bufferMinLevel\":0,\"bufferMaxLevel\":0,"
  "\"qBufferLevelVideo\":0,\"srcBufferLevelVideo\":{\"minimum\":0,\"maximum\":8388608},"
  "\"qBufferLevelAudio\":0,\"srcBufferLevelAudio\":{\"minimum\":0,\"maximum\":2097152}}}}}]}";

// Hands over what is due within `until` ms of the clip's start. 0 = the TV refuses it.
static int feed(uint64_t *n, int64_t until) {
  for (;;) {
    const uint64_t round = *n / (uint64_t)C.n;
    const int i = (int)(*n % (uint64_t)C.n);
    const int64_t shown = (int64_t)(round * (uint64_t)C.n + C.at[i].shown);
    int r;
    if ((int64_t)*n * 1000 / FPS > until) return 1;
    r = starfish_feed(STARFISH_VIDEO, C.at[i].data, C.at[i].size, (long long)THD_LEAD_NS + shown * FRAME_NS);
    if (r < 0) return 0;
    if (!r) return 1;
    ++*n;
  }
}

static char mode[40];   // the TV's picture mode, "" = it does not say
static void askMode(TvBus *bus) {
  char reply[2048], s[40];
  mode[0] = 0;
  tv_bus_ask(bus, "settingsservice/getSystemSettings", "{\"category\":\"picture\",\"keys\":[\"pictureMode\"]}", reply, sizeof reply, 500);
  if (js_text(reply, reply + strlen(reply), "pictureMode", s, sizeof s)) snprintf(mode, sizeof mode, "%s", s);
}

static void look(unsigned my, uint64_t fed, int sound, const char *trouble) {
  char hdr[32], place[32];
  const long long at = starfish_at();
  starfish_hdr(hdr, sizeof hdr);
  pthread_mutex_lock(&lock);
  if (my == turn) {
    found.dolby = dolby_is(hdr, mode);
    found.sound = sound;
    if (at < 0) snprintf(place, sizeof place, "-"); else snprintf(place, sizeof place, "%.1f s", (double)at / 1e9);
    snprintf(facts, sizeof facts, "%s" DOT "%s" DOT "%s" DOT "%llu, %d" DOT "%d%s%s", hdr[0] ? hdr : "-", mode[0] ? mode : "-", place,
             (unsigned long long)fed, starfish_dropped(), starfish_error(), trouble ? DOT : "", trouble ? trouble : "");
  }
  pthread_mutex_unlock(&lock);
}

static void run(unsigned my, TvBus *bus) {
  char path[512], load[2400], win[64];
  const char *trouble = NULL;
  uint64_t fed = 0;
  int64_t t, played = 0, asked = 0;
  int sound, s;
  pthread_mutex_lock(&lock);
  snprintf(path, sizeof path, "%s", file); snprintf(win, sizeof win, "%s", window); sound = wantsSound ? DVT_YES : DVT_UNKNOWN;
  pthread_mutex_unlock(&lock);
  mode[0] = 0;
  if (!clipRead(path)) { SAY("no clip: %s", path); trouble = "clip"; goto over; }
  snprintf(load, sizeof load, PAYLOAD, win);
  note("load");
  if (!starfish_load(load)) { trouble = "load"; goto over; }
  note("loading");
  for (t = now_ms(); wanted(my) && !starfish_loaded(); nap(10)) {
    if (starfish_error()) { trouble = "refused"; goto over; }
    if (now_ms() - t > 10000) { trouble = "not loaded"; goto over; }
  }
  pthread_mutex_lock(&lock); placeDue = my == turn; pthread_mutex_unlock(&lock);
  note("feed");
  if (!feed(&fed, AHEAD_MS)) { trouble = "feed"; goto over; }
  if (sound == DVT_YES) {
    // THE SOUNDBAR FIRST: it takes about a second to switch, and the picture would be gone
    // from the beginning by then. Both start together afterwards.
    void *picture = starfish_pipeline();
    note(picture ? "sound" : "sound without a clock");
    if (picture) { truehd_with(picture); truehd_play(); }
    for (t = now_ms(); picture && wanted(my) && (s = truehd_state()) != THD_WAITING; nap(10))
      if (s == THD_MIXED || s == THD_FAILED || now_ms() - t > 16000) { truehd_stop(); picture = NULL; }
    if (!picture) sound = DVT_NO;
  }
  if (!wanted(my)) goto over;
  note("play");
  if (!starfish_play()) { trouble = "play"; goto over; }
  played = now_ms();
  tell(my, DVT_PLAYING);
  while (wanted(my)) {
    if (!feed(&fed, now_ms() - played + AHEAD_MS)) { trouble = "feed"; break; }
    if (starfish_error()) { trouble = "stopped"; break; }
    if (sound == DVT_YES && ((s = truehd_state()) == THD_MIXED || s == THD_FAILED)) sound = DVT_NO;
    if (now_ms() - asked > 2000) { askMode(bus); asked = now_ms(); }
    look(my, fed, sound, NULL);
    nap(20);
  }
over:
  if (trouble) SAY("trouble: %s", trouble);
  look(my, fed, sound, trouble);
  note("close");
  truehd_stop();
  for (t = now_ms(); !truehd_quiet() && now_ms() - t < 8000; ) nap(10);
  truehd_with(NULL);
  starfish_close();
  clipFree();
  note(NULL);
  if (played) SAY("over: %llu pictures in %lld ms", (unsigned long long)fed, (long long)(now_ms() - played));
  if (trouble) tell(my, DVT_FAILED);
}

static void *work(void *arg) {
  static pthread_mutex_t one = PTHREAD_MUTEX_INITIALIZER;   // the card before may still be leaving
  const unsigned my = (unsigned)(size_t)arg;
  char step[40];
  TvBus *bus = NULL;
  pthread_mutex_lock(&one);
  if (mine(my)) {
    const int left = noteLeft(step, sizeof step), parts = starfish_has();
    if (left) SAY("the last test ended at: %s", step);
    bus = tv_bus_open("roroflix-dv");
    pthread_mutex_lock(&lock);
    if (my == turn) {
      found.parts = parts; found.cutShort = left;
      if (left) snprintf(facts, sizeof facts, "%s", step);
    }
    pthread_mutex_unlock(&lock);
    tell(my, DVT_READY);
  }
  while (mine(my)) {
    if (wanted(my)) run(my, bus);
    nap(20);
  }
  tv_bus_close(bus);
  pthread_mutex_unlock(&one);
  return NULL;
}

#else
// --- a pretend TV, for the preview and the walks -----------------------------------------
// NV_DOLBY says which: "no-parts", "hdr10" (it shows it in HDR10 and the soundbar does not
// switch), "fails", "cut" (the app closed last time), or one where all of it works.
#ifndef __EMSCRIPTEN__
#include <SDL2/SDL.h>
#include <unistd.h>
static void *work(void *arg) {
  const unsigned my = (unsigned)(size_t)arg;
  const char *as = getenv("NV_DOLBY");
  Uint32 since = 0;
  if (!as) as = "";
  usleep(400000);
  pthread_mutex_lock(&lock);
  if (my == turn) {
    found.parts = strcmp(as, "no-parts") != 0; found.cutShort = !strcmp(as, "cut");
    if (found.cutShort) snprintf(facts, sizeof facts, "load");
  }
  pthread_mutex_unlock(&lock);
  tell(my, DVT_READY);
  while (mine(my)) {
    if (!wanted(my)) since = 0;
    else if (!since) since = SDL_GetTicks() | 1u;
    else if (SDL_GetTicks() - since > 1500u) {
      const int good = strcmp(as, "hdr10") != 0;
      pthread_mutex_lock(&lock);
      found.dolby = good; found.sound = wantsSound ? good : DVT_UNKNOWN;
      snprintf(facts, sizeof facts, "%s", !strcmp(as, "fails") ? "-  \xC2\xB7  -  \xC2\xB7  601  \xC2\xB7  refused"
               : good ? "DolbyVision  \xC2\xB7  dolbyHdrCinema  \xC2\xB7  0" : "HDR10  \xC2\xB7  hdrCinema  \xC2\xB7  0");
      pthread_mutex_unlock(&lock);
      tell(my, !strcmp(as, "fails") ? DVT_FAILED : DVT_PLAYING);
    }
    usleep(15000);
  }
  return NULL;
}
#else
static void *work(void *arg) { tell((unsigned)(size_t)arg, DVT_FAILED); return NULL; }
#endif
#endif
