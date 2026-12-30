// WHAT THE TV SAYS OF A FILM'S SOUND, played back to src/video.c as Roro's C4 sent it
// (webOS 24, log of 2026-12-26). The simulator build leaves the TV half of video.c out;
// here it is the whole file, with a bus that only hands over events.
#include "../src/video.c"
#include <assert.h>

// What the events reach outside of it.
void milestone(const char *text) { (void)text; }
const char *i18n(const char *text) { return text; }
int settings_own_player(void) { return 0; }
char *net_download_span(void) { return NULL; }
static int noCall(LSHandle *h, const char *uri, const char *load, Filter cb, void *ctx, unsigned long *token, void *error) {
  (void)h; (void)uri; (void)load; (void)cb; (void)ctx; (void)token; (void)error; return 1; }

static const char *event;
static const char *payload(LSMessage *m) { (void)m; return event; }
static int failures;
static void say(const char *json) { event = json; toEvent(NULL, NULL, (void *)(uintptr_t)session); }
static void check(int ok, const char *what) { printf("  %-70s %s\n", what, ok ? "ok" : "FAILED"); failures += !ok; }
static void begin(void) {
  nAudio = nSub = 0; ready = 0; audioNotSup = 0; saidTrack = -1; saidAtmos = audioHeard = fileTrueHD = 0;
  snprintf(media, sizeof media, "_test");
}
#define NONE "\"pid\":-1,\"ctag\":-1,\"audioType\":0,"
#define END "\"trackId\":-1,\"bitRate\":0,\"immersive\":\"none\",\"periodStart\":0}"
#define SOURCE(tracks) "{\"sourceInfo\":{\"numPrograms\":1,\"container\":\"mkv\",\"programInfo\":[{\"duration\":6064096,\"numAudioTracks\":2,\"audioTrackInfo\":[" tracks "],\"numVideoTracks\":1,\"videoTrackInfo\":[{\"codec\":\"HEVC\"}]}],\"mediaId\":\"_test\"}}"

int main(void) {
  lsPayload = payload; lsCall = noCall;
  puts("Groundhog Day: TrueHD first in the file");
  begin();
  say("{\"error\":{\"errorCode\":200,\"errorText\":\"Audio Codec Not Supported\",\"mediaId\":\"_test\"}}");
  check(video_audio_not_supported() && !video_silent(), "the TV reports the TrueHD track while it loads: not silent yet");
  say("{\"audioInfo\":{\"track\":0,\"dualMono\":false,\"codec-name\":\"dts_hd_ma\",\"mediaId\":\"_test\"}}");
  say("{\"audioInfo\":{\"track\":0,\"immersive\":\"none\",\"mediaId\":\"_test\"}}");
  say(SOURCE("{\"sampleRate\":48,\"channels\":6,\"language\":\"en\"," NONE "\"codec\":\"dts\"," END ",{\"sampleRate\":48,\"channels\":6,\"language\":\"en\"," NONE "\"codec\":\"ac3\"," END));
  ready = 1;
  check(video_n_audio() == 2, "two tracks listed");
  check(!video_silent(), "another one plays: the film is not silent");
  check(strstr(video_audio(0)->label2, "DTS 5.1") != NULL, "the first is DTS, not Atmos");
  check(strstr(video_audio(1)->label2, "Dolby Digital 5.1") != NULL, "the second is Dolby Digital");
  check(!video_has_atmos(), "no Atmos");
  printf("    %s | %s\n", video_audio(0)->label2, video_audio(1)->label2);

  puts("A film with Atmos, which the TV says of the playing track only");
  begin();
  say(SOURCE("{\"sampleRate\":48,\"channels\":6,\"language\":\"it\"," NONE "\"codec\":\"ac3\"," END ",{\"sampleRate\":48,\"channels\":6,\"language\":\"en\"," NONE END));
  ready = 1;
  say("{\"audioInfo\":{\"track\":1,\"immersive\":\"ATMOS\",\"mediaId\":\"_test\"}}");
  check(video_has_atmos() && strstr(video_audio(1)->label2, "Atmos 5.1") != NULL, "the one that plays is Atmos 5.1");
  check(!strstr(video_audio(0)->label2, "Atmos"), "the other one isn't called that");
  say("{\"audioInfo\":{\"track\":1,\"dualMono\":false,\"mediaId\":\"_test\"}}");
  check(video_has_atmos(), "an event that says nothing of it changes nothing");
  begin();
  say("{\"audioInfo\":{\"track\":1,\"immersive\":\"ATMOS\",\"mediaId\":\"_test\"}}");
  say(SOURCE("{\"channels\":6,\"language\":\"it\"," NONE END ",{\"channels\":6,\"language\":\"en\"," NONE END));
  check(strstr(video_audio(1)->label2, "Atmos 5.1") != NULL, "said before the list came: kept");

  puts("TrueHD and nothing else");
  begin();
  say("{\"error\":{\"errorCode\":200,\"errorText\":\"Audio Codec Not Supported\",\"mediaId\":\"_test\"}}");
  say(SOURCE(""));
  ready = 1;
  check(video_n_audio() == 0 && video_silent(), "no track left: silent");
  printf(failures ? "%d FAILED\n" : "tv_events: ok\n", failures);
  return failures != 0;
}
