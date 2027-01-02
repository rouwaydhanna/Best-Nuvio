// See tests/film_tv.sh.
#include "../src/video.c"
#include "film_pretend.h"

void milestone(const char *text) { printf("[m] %s\n", text); }
static int wantsOwn = 1;
int settings_own_player(void) { return wantsOwn; }
// Nothing goes through NordVPN here: the address stays as it is.
int live_relay_way(const char *url, const char *headers, char *dst, unsigned size) { (void)headers; snprintf(dst, size, "%s", url); return 1; }

// --- LG's film player and the bus it answers on ---
typedef struct { gint64 due; Filter cb; void *ctx; char text[1400]; } Letter;
static Letter post[64];
static pthread_mutex_t postLock = PTHREAD_MUTEX_INITIALIZER;
static char calls[60000];                      // "method json", each on a new line
static struct { int n, loaded, playing; double at; Filter cb; void *ctx; gint64 since, told; char id[20], url[400]; } ums;
static int umsAt_overlap;

static const char *payload(LSMessage *m) { return (const char *)m; }
static void mail(int ms, Filter cb, void *ctx, const char *text) {
  pthread_mutex_lock(&postLock);
  for (int i = 0; i < 64; i++) if (!post[i].due) { post[i] = (Letter){ g_get_monotonic_time() + ms * 1000, cb, ctx, "" }; snprintf(post[i].text, sizeof post[i].text, "%s", text); break; }
  pthread_mutex_unlock(&postLock);
}
static int busCall(LSHandle *h, const char *uri, const char *load, Filter cb, void *ctx, unsigned long *token, void *error) {
  const char *method = strrchr(uri, '/') + 1;
  char s[1400];
  (void)h; (void)token; (void)error;
  { const size_t n = strlen(calls); if (n + strlen(load) + 60 < sizeof calls) snprintf(calls + n, sizeof calls - n, "\n%s %s", method, load); }
  if (!strcmp(method, "load")) {
    if (pl->loads > pl->unloads) umsAt_overlap++;
    js_text(load, NULL, "uri", ums.url, sizeof ums.url);
    ums.loaded = ums.playing = 0; ums.at = 0; ums.cb = NULL;
    snprintf(ums.id, sizeof ums.id, "_ums%d", ++ums.n);
    snprintf(s, sizeof s, "{\"returnValue\":true,\"mediaId\":\"%s\"}", ums.id);
    mail(40, cb, ctx, s);
  }
  if (!strstr(load, ums.id) || !ums.id[0]) return 1;
  if (!strcmp(method, "subscribe")) {
    ums.cb = cb; ums.ctx = ctx;
    mail(80, cb, ctx, "{\"sourceInfo\":{\"audioTrackInfo\":[{\"language\":\"en\",\"codec\":\"ac3\",\"channels\":6,\"immersive\":\"none\"},{\"language\":\"sv\",\"codec\":\"eac3\",\"channels\":6,\"immersive\":\"none\"},{\"language\":\"en\",\"codec\":\"flac\",\"channels\":2,\"immersive\":\"none\"}],\"subtitleTrackInfo\":[]}}");
    mail(90, cb, ctx, "{\"videoInfo\":{\"width\":320,\"height\":180,\"hdrType\":\"HDR10\"}}");
    mail(100, cb, ctx, "{\"duration\":30000}");
    mail(120, cb, ctx, "{\"loadCompleted\":true}");
  }
  if (!strcmp(method, "play") && ums.cb) { ums.playing = 1; ums.since = g_get_monotonic_time(); mail(20, ums.cb, ums.ctx, "{\"playing\":true}"); }
  if (!strcmp(method, "pause") && ums.cb) { ums.playing = 0; mail(20, ums.cb, ums.ctx, "{\"paused\":true}"); }
  if (!strcmp(method, "seek") && ums.cb) { ums.at = numberOf(load, "\"position\":") / 1000; ums.since = g_get_monotonic_time(); mail(150, ums.cb, ums.ctx, "{\"seekDone\":true}"); }
  if (!strcmp(method, "unload")) { ums.cb = NULL; ums.id[0] = 0; ums.playing = 0; }
  return 1;
}
static int stuck;                              // it says "playing" and its clock stands still
static void *busLoop(void *u) {
  (void)u;
  for (;;) {
    Letter l = { 0 };
    const gint64 now = g_get_monotonic_time();
    pthread_mutex_lock(&postLock);
    int k = -1;
    for (int i = 0; i < 64; i++) if (post[i].due && post[i].due <= now && (k < 0 || post[i].due < post[k].due)) k = i;
    if (k >= 0) { l = post[k]; post[k].due = 0; }
    pthread_mutex_unlock(&postLock);
    if (l.due) { l.cb(NULL, (LSMessage *)l.text, l.ctx); continue; }
    if (ums.cb && ums.playing && now - ums.told > 200000) {
      char s[80];
      ums.told = now;
      snprintf(s, sizeof s, "{\"currentTime\":%d}", stuck ? 64000 : (int)((ums.at + (double)(now - ums.since) / 1e6) * 1000));
      ums.cb(NULL, (LSMessage *)s, ums.ctx);
    }
    usleep(3000);
  }
  return NULL;
}
static int asked(const char *what) { return strstr(calls, what) != NULL; }

// --- the TV's window ---
static int placed, cropped, places[8];
static int winPlace(const char *id, SDL_Rect *src, SDL_Rect *dst) { (void)id; placed++; places[0] = src->w; places[1] = dst->w; return 1; }
static int winCrop(const char *id, SDL_Rect *org, SDL_Rect *src, SDL_Rect *dst) { (void)id; (void)org; (void)src; (void)dst; cropped++; return 1; }

// --- the app ---
static double lastPos; static int back;        // the clock going back without being asked to
static void frame(void) {
  video_pump();
  const double p = video_pos();
  if (p < lastPos - .3) back++;
  lastPos = p;
  usleep(8000);
}
#define UNTIL(c, ms) ({ int ok_ = 0; const gint64 end_ = g_get_monotonic_time() + (gint64)(ms) * 1000; while (!(ok_ = !!(c)) && g_get_monotonic_time() < end_) frame(); ok_; })
static void wait_ms(int ms) { UNTIL(0, ms); }
static const char *address(const char *file) { static char u[600]; snprintf(u, sizeof u, "%s/%s", base, file); return u; }
static void again(void) {
  video_stop();
  UNTIL(film_gone(), 5000);
  memset(pl, 0, sizeof *pl);
  pl->film = 1; pl->room = 3000000; pl->hdr = NULL;
  screen->n = 0; nHeard = 0; placed = cropped = 0; calls[0] = 0; umsAt_overlap = 0; ums.n = 0; ums.id[0] = 0; ums.url[0] = 0;
  nFilmNot = 0; memset(filmNot, 0, sizeof filmNot); filmLostAt = 0;
  back = 0; lastPos = 0;
}
static int play(const char *file, int film) { video_set_dv(film); video_set_headers(""); video_set_mp4(0); video_set_film(film); return video_play(address(file)); }

int main(int argc, char **argv) {
  pthread_t t;
  if (argc < 4 || !pretend_begin(argv[1], argv[2])) return 1;
  const char *only = argv[3];
  if (!film_can()) OK(canNow(), "LG's library opens behind the app's back");
  on = 1; lsCall = busCall; lsPayload = payload;
  snprintf(expWin, sizeof expWin, "_Window_Id_7"); sdlExpWindow = winPlace; sdlExpCrop = winCrop;
  pthread_create(&t, NULL, busLoop, NULL);
#define PART(name) if (!only[0] || !strcmp(only, name))

  PART("own") {
    puts("a film with Dolby Vision and TrueHD");
    again();
    OK(play("whole.mkv", 1), "asked for");
    OK(UNTIL(video_ready() && video_playing(), 9000), "it plays");
    OK(!asked("\nload ") && pl->loads == 1, "LG's film player knows nothing of it");
    OK(video_own() && video_active() && video_n_audio() == 4 && fabs(video_duration() - 30) < .5 && video_width() == 320, "the app knows what it is");
    OK(video_audio(0)->calledAtmos && strstr(video_audio(0)->label2, "TrueHD") && strstr(video_audio(1)->label2, "Dolby Digital"), "and its sound: %s | %s", video_audio(0)->label2, video_audio(1)->label2);
    OK(UNTIL(video_pos() > 2, 6000) && !back, "the clock moves");
    OK(UNTIL(video_mkv_probed() == 1, 6000) && video_n_subtitle() == 3, "its three subtitles (%d)", video_n_subtitle());
    for (int i = 0; i < video_n_subtitle(); i++) printf("  ...   %s | %s | %s | track %d, the file's %d\n", video_subtitle(i)->lang, video_subtitle(i)->codec, video_subtitle(i)->label2, video_subtitle(i)->numberMkv, video_subtitle_ordinal_mkv(i));
    { int right = 0;
      for (int i = 0; i < video_n_subtitle(); i++) {
        const VideoTrack *t = video_subtitle(i);
        right += (!strcmp(t->codec, "S_TEXT/UTF8") && t->numberMkv == 6 && !strncmp(t->lang, "sw", 2)) || (!strcmp(t->codec, "S_TEXT/ASS") && t->numberMkv == 8) || (!strcmp(t->codec, "S_HDMV/PGS") && t->numberMkv == 7);
      }
      OK(right == 3, "each with its own number, for the app to draw"); }
    OK(placed == 1 && places[1] == 1920, "on the whole screen (%d)", placed);
    OK(UNTIL(video_has_dolby_vision(), 5000), "and it says Dolby Vision");
    OK(video_buffer_end() > video_pos(), "it knows how far it has loaded (%.1f)", video_buffer_end());
    video_pause(1);
    OK(!video_playing(), "a pause");
    wait_ms(700);
    { const double p = video_pos(); wait_ms(500); OK(fabs(video_pos() - p) < .05, "stands still"); }
    video_pause(0); wait_ms(600);
    video_fetch(20); lastPos = 20;
    OK(video_seeking() && video_pos() >= 20, "a jump shows at once");
    OK(UNTIL(!video_seeking(), 6000) && video_pos() > 17.5 && video_pos() < 21, "and arrives (%.1f)", video_pos());
    back = 0; lastPos = video_pos(); wait_ms(1200);
    OK(!back && pl->seeks == 1 && pl->loads == 1, "without going back again");
    video_window_source(0, 20, 320, 140, 0, 0, 1920, 1080);
    OK(cropped == 1, "zoomed");
    video_choose_audio(2);
    OK(video_audio_current() == 2, "another sound");
    OK(UNTIL(pl->loads == 2, 5000) && UNTIL(video_buffering_ms() == 0 && screen->n && pl->fed > 60, 6000), "loaded anew for it");
    wait_ms(900);
    OK(video_audio_current() == 2 && cropped >= 2, "the zoom is there again");
    OK(!asked("\nload "), "all of it without LG's");

    puts("speed is LG's");
    { const double p = video_pos();
      video_speed(1.5);
      OK(UNTIL(asked("\nload "), 5000) && UNTIL(video_ready() && !video_seeking(), 6000), "it takes over");
      wait_ms(700);
      OK(!umsAt_overlap && strstr(ums.url, "whole.mkv"), "once our player had let go");
      OK(fabs(video_pos() - p) < 4, "at the same place (%.1f, was %.1f)", video_pos(), p);
      OK(asked("\"playRate\":1.50") && asked("\"type\":\"audio\",\"index\":1}"), "with the speed and the sound"); }
    OK(!video_own() && video_n_audio() == 3, "the app knows LG's list");
    OK(!strcmp(video_own_left(), "asked for"), "and why (%s)", video_own_left());
  }

  PART("resume") {
    puts("where it was left, with the sound asked for");
    again();
    play("whole.mkv", 1);
    OK(UNTIL(video_can_land(), 6000), "it waits to be told");
    video_fetch(14); video_choose_audio(1); lastPos = 14; back = 0;
    OK(UNTIL(video_ready() && video_playing() && !video_seeking(), 8000), "it plays");
    OK(pl->loads == 1 && !pl->seeks && strstr(pl->payload, "\"audio\":\"AC3\""), "loaded once, there and with that");
    OK(video_pos() > 11.5 && video_pos() < 15, "at its place (%.1f)", video_pos());

    puts("held back by a card");
    again();
    video_hold(1);
    play("whole.mkv", 1);
    OK(UNTIL(video_ready(), 8000), "loaded behind it");
    wait_ms(800);
    OK(!video_playing() && !pl->plays, "and waiting");
    video_hold(0);
    OK(UNTIL(video_playing() && video_pos() > .5, 5000), "then it plays");

    puts("the same source again, paused");
    video_fetch(10); UNTIL(!video_seeking(), 5000);
    video_reload(1);
    OK(UNTIL(video_can_land(), 6000), "opened again");
    video_fetch(10);
    OK(UNTIL(video_ready(), 8000), "loaded");
    wait_ms(500);
    OK(!video_playing() && video_pos() > 7.5 && video_pos() < 10.5, "and paused there (%.1f)", video_pos());
    video_pause(0);
    OK(UNTIL(video_playing() && !video_seeking(), 3000), "until play");
    OK(!asked("\nload "), "all of it without LG's");
  }

  PART("lgs") {
    puts("films that are LG's");
    again();
    video_play_em("", 0); video_stop();
    video_set_film(1); startRequest = 12;
    video_play(address("plain.mkv"));
    OK(UNTIL(asked("\nload "), 6000) && pl->loads == 0, "no Dolby Vision and no TrueHD");
    OK(UNTIL(video_ready() && video_playing() && asked("seek "), 5000) && video_pos() > 11, "it starts where it was asked to (%.1f)", video_pos());
    calls[0] = 0;
    play("plain.mkv", 1);
    OK(asked("\nload "), "the next time it is not looked at again");
    again(); wantsOwn = 0;
    play("whole.mkv", 1);
    OK(asked("\nload ") && film_state() == FILM_OFF, "the setting is off");
    again(); wantsOwn = 1;
    play("whole.mkv", 0);
    OK(asked("\nload ") && film_state() == FILM_OFF, "nothing in its name");
    again();
    video_set_film(1); video_set_mp4(1); video_play(address("whole.mkv"));
    OK(asked("\nload ") && film_state() == FILM_OFF, "an MP4: LG's shows Dolby Vision in it");

    puts("a channel says what kind of stream it is");
    again(); wait_ms(300); video_set_hls(1); play("plain.mkv", 0);
    OK(UNTIL(asked("\nload "), 2000) && asked("\"payload\":{\"mediaTransportType\":\"HLS\",\"option\":{") && !asked("useSeekableRanges") && !asked("bufferControl"), "beside its options, where LG looks for it");
    OK(UNTIL(video_sized(), 3000) && video_width() == 320, "and it told its size");
    OK(!asked("adaptiveStreaming"), "and nothing of a quality it wasn't told");
    again(); wait_ms(300); video_set_hls(1); video_set_hls_start(6000); play("plain.mkv", 0);
    OK(UNTIL(asked("\nload "), 2000) && asked("\"option\":{\"adaptiveStreaming\":{\"maxWidth\":3840,\"maxHeight\":2160,\"bps\":{\"start\":6000000}},\"appId\""), "the quality to open in");
    again(); wait_ms(300); play("plain.mkv", 0);
    OK(!video_sized(), "a guess is not its size");
    OK(UNTIL(asked("\nload "), 2000) && !asked("mediaTransportType") && asked("\"option\":{\"useSeekableRanges\":true,\"appId\"") && asked("\"bufferControl\""), "a film goes as it always did");

    puts("a channel: loaded is not a picture yet");
    again(); play("plain.mkv", 1); UNTIL(video_ready(), 4000);
    video_stop(); stuck = 1;
    play("plain.mkv", 0);
    UNTIL(video_ready() && video_playing(), 4000);
    OK(!UNTIL(video_moves(), 900) && video_ready(), "the clock stands still: no picture");
    stuck = 0;
    OK(UNTIL(video_moves(), 2000), "it moves: there it is");
    play("plain.mkv", 0);
    OK(!video_moves(), "the next one starts over");

    puts("a trailer right after a film");
    again();
    play("whole.mkv", 1);
    UNTIL(video_playing() && video_pos() > .5, 8000);
    play("plain.mkv", 0);
    OK(UNTIL(asked("\nload "), 5000) && !umsAt_overlap && pl->unloads == 1, "LG's player gets the decoder when it is free");
    OK(UNTIL(video_playing(), 5000) && !video_own(), "and plays");

    puts("a sound that only LG's player has");
    again();
    play("whole.mkv", 1);
    UNTIL(video_playing() && video_pos() > 3, 9000);
    OK(video_audio_leaves(3) && !video_audio_leaves(1), "it is known before");
    video_choose_audio(3);
    OK(UNTIL(asked("\nload ") && video_ready() && !video_seeking(), 8000), "it takes over");
    wait_ms(500);
    OK(asked("\"type\":\"audio\",\"index\":2}") && video_pos() > 2 && video_pos() < 8, "with that sound, there (%.1f)", video_pos());
  }

  PART("trouble") {
    puts("LG's library refuses the film");
    again();
    pl->fails = 1;
    play("whole.mkv", 1);
    UNTIL(video_can_land(), 5000);
    video_fetch(9);
    OK(UNTIL(asked("\nload "), 8000), "LG's film player takes over");
    OK(UNTIL(video_ready() && video_playing() && !video_seeking(), 6000) && video_pos() > 7.5 && video_pos() < 11, "at the same place (%.1f)", video_pos());

    puts("the TV takes it away");
    again();
    play("whole.mkv", 1);
    UNTIL(video_playing() && video_pos() > 5, 12000);
    pl->breaks = 1;
    OK(UNTIL(pl->loads == 2, 8000) && !asked("\nload "), "ours again");
    OK(UNTIL(video_ready() && !video_seeking() && video_playing(), 6000) && video_pos() > 3.5 && video_pos() < 9, "at the same place (%.1f)", video_pos());
    wait_ms(500);
    pl->breaks = 1;
    OK(UNTIL(asked("\nload "), 8000) && !umsAt_overlap, "the second time LG's");
    OK(UNTIL(video_ready() && video_playing(), 6000), "which plays");

    puts("the next episode");
    again();
    play("whole.mkv", 1);
    UNTIL(video_playing() && video_pos() > 1, 9000);
    play("thd.mkv", 1); lastPos = 0;
    OK(UNTIL(video_ready() && video_playing() && video_pos() > .5, 9000) && video_pos() < 3, "from its beginning (%.1f)", video_pos());
    OK(video_n_audio() == 2 && !video_n_subtitle() && !asked("\nload ") && pl->loads == 2 && pl->unloads == 1, "with its own tracks, in the same player");

    puts("in and out again");
    again();
    for (int i = 0; i < 6; i++) { play("whole.mkv", 1); wait_ms(90 + i * 110); video_stop(); }
    play("whole.mkv", 1);
    OK(UNTIL(video_playing() && video_pos() > 1, 15000) && !asked("\nload "), "the last one plays");
    OK(pl->loads == pl->unloads + 1, "and nothing of the others is left (%d, %d)", pl->loads, pl->unloads);
    { const gint64 since = g_get_monotonic_time();
      loop = NULL; bus = NULL;
      video_end();
      OK(film_gone() && g_get_monotonic_time() - since < 2000000, "the end of the app"); }
  }
  puts(faults ? "FAILED" : "PASS");
  fflush(stdout);
  _exit(faults);
}
