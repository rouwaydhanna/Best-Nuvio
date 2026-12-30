// See subtitle_auto.sh. The real decision, over a pretend film and pretend add-ons.
#include "../src/tracks.c"
#include <assert.h>

static VideoTrack subs[4], audio[3];
static int nSubs, nAudio, audioNow, engineNow, probed, probes;
static Subtitle fromAddon[2];
static int nFromAddon, addonsReady, asksAgain;
static unsigned version;
static CatItem film;
static char prefTitle[16], stored[16];
static double buffer;

const char *i18n(const char *s) { return s; }
int  video_n_subtitle(void) { return nSubs; }
int  video_n_audio(void) { return nAudio; }
const VideoTrack *video_subtitle(int i) { return i >= 0 && i < nSubs ? &subs[i] : NULL; }
const VideoTrack *video_audio(int i) { return i >= 0 && i < nAudio ? &audio[i] : NULL; }
int  video_audio_current(void) { return audioNow; }
int  video_audio_leaves(int i) { (void)i; return 0; }
void video_choose_audio(int i) { audioNow = i; }
int  video_subtitle_current(void) { return -1; }
int  video_mkv_probed(void) { return probed; }
void video_probe_mkv_now(void) { probes++; }
double video_buffer_end(void) { return buffer; }
double video_pos(void) { return 0; }
double video_fps_current(void) { return 0; }
int  player_is_open(void) { return 1; }
int  player_with_video(void) { return 1; }
int  player_index(void) { return 0; }
const char *player_id_channel(void) { return ""; }
int  player_subtitles_pending(void) { return asksAgain; }
void player_sub_sync_clear(void) {}
VideoSubtitleStyle *player_sub_style(void) { static VideoSubtitleStyle s; return &s; }
void player_sub_style_changed(void) {}
const CatItem *cat_item(int i) { (void)i; return &film; }
int  addons_n_subtitles(void) { return nFromAddon; }
const Subtitle *addons_subtitle(int i) { return i >= 0 && i < nFromAddon ? &fromAddon[i] : NULL; }
int  addons_subtitles_ready(void) { return addonsReady; }
unsigned addons_subtitles_version(void) { return version; }
int  subtitle_engine_selected(void) { return engineNow; }
void subtitle_engine_select(int i, const char *u) { (void)u; engineNow = i; }
void subtitle_engine_select_headers(int i, const char *u, const char *h) { (void)u; (void)h; engineNow = i; }
void subtitle_engine_reset(void) { engineNow = -1; }
void autosync_cancel(void) {}
int  stream_current(void) { return -1; }
const Stream *stream_item(int i) { (void)i; return NULL; }
const char *sub_pref_of_title(const char *id) { (void)id; return prefTitle[0] ? prefTitle : NULL; }
void sub_pref_store(const char *id, const char *l) { (void)id; snprintf(stored, sizeof stored, "%s", l); }

// No timing remembered, and none to remember.
void sub_memo_key(char *d, size_t n, const char *a, const char *b, const char *c) { (void)a; (void)b; (void)c; if (n) d[0] = 0; }
int  sub_memo_fetch(const char *k, int *d, double *s, int *o) { (void)k; (void)d; (void)s; (void)o; return 0; }
int  sub_memo_pieces(const char *k, double *a, double *b) { (void)k; (void)a; (void)b; return 0; }
void sub_memo_store_pieces(const char *k, int d, double s, int o, int n, const double *a, const double *b) {
  (void)k; (void)d; (void)s; (void)o; (void)n; (void)a; (void)b; }
int  player_sub_pieces(double *a, double *b) { (void)a; (void)b; return 0; }
void player_sub_pieces_set(int n, const double *a, const double *b) { (void)n; (void)a; (void)b; }
double player_sub_scale(void) { return 1; }
void player_sub_scale_set(double s) { (void)s; }
void player_toast(const char *t, unsigned ms) { (void)t; (void)ms; }
void player_episode_current(int *t, int *e) { *t = *e = 0; }

static void track(VideoTrack *t, const char *lang, const char *name, int forced) {
  memset(t, 0, sizeof *t); t->forced = forced;
  snprintf(t->lang, sizeof t->lang, "%s", lang); snprintf(t->label2, sizeof t->label2, "%s", name);
}
static void addon(const char *lang) {
  memset(&fromAddon[0], 0, sizeof fromAddon[0]);
  snprintf(fromAddon[0].lang, sizeof fromAddon[0].lang, "%s", lang);
  snprintf(fromAddon[0].url, sizeof fromAddon[0].url, "http://x/%s.srt", lang);
  nFromAddon = 1; version++;
}
// A film whose file has a Czech and an English subtitle, not tagged for the TV yet.
static void opens(void) {
  tracks_restart();
  snprintf(film.imdb, sizeof film.imdb, "tt18270542");
  track(&subs[0], "", "Subtitle 1", 0); track(&subs[1], "", "Subtitle 2", 0); nSubs = 2;
  track(&audio[0], "cs", "", 0); track(&audio[1], "en", "", 0); nAudio = 2; audioNow = 0;
  probed = probes = nFromAddon = asksAgain = 0; addonsReady = 1; buffer = 0; version++;
  prefTitle[0] = stored[0] = 0;
  lang_local_subtitle("en"); lang_set_original("");
}
static void theProbeReturns(void) {
  track(&subs[0], "cze", "Czech", 0); track(&subs[1], "eng", "English", 0); probed = 1;
}

int main(void) {
  // Whatever the clock says on the first frame, the wait for the languages is a
  // wait: on an even tick it used to end there, with no subtitle.
  for (Uint32 t0 = 5000; t0 < 5004; t0++) {
    opens();
    for (Uint32 t = t0; t < t0 + 3000; t += 16) subtitleAuto(t);
    assert(subtitleActive() < 0 && subAuto == 1);
    theProbeReturns(); subtitleAuto(t0 + 3016);
    assert(subtitleActive() == 1);
  }
  opens(); theProbeReturns(); subtitleAuto(0);           // a clock at zero is a time too
  assert(subtitleActive() == 1);

  // The add-ons are about to be asked again with the file's hash: not empty yet.
  opens(); nSubs = 0; probed = 2; asksAgain = 1;
  subtitleAuto(8000); assert(subAuto == 1);
  asksAgain = 0; addon("en"); subtitleAuto(8016);
  assert(subtitleActive() == 0 && subExternal == 0);
  // They had nothing, and a later answer has.
  opens(); nSubs = 0; probed = 2;
  subtitleAuto(8000); subtitleAuto(9000); assert(subtitleActive() < 0);
  addon("en"); subtitleAuto(20000); assert(subExternal == 0);
  // But not after a minute: a line that pops up by then startles.
  opens(); nSubs = 0; probed = 2;
  subtitleAuto(8000); subtitleAuto(68001); addon("en"); subtitleAuto(68016);
  assert(subtitleActive() < 0 && !subAuto);

  // Only the signs in English: the add-on's whole one goes first, and stays.
  opens(); probed = 1; track(&subs[1], "eng", "English  Forced", 0); addon("en");
  subtitleAuto(8000); assert(subExternal == 2);
  preferEmbedded(); assert(subExternal == 2);
  // The whole one after it in the file.
  opens(); probed = 1; track(&subs[0], "eng", "English", 1); track(&subs[1], "eng", "English", 0);
  subtitleAuto(8000); assert(subtitleActive() == 1);
  // Nothing better than the signs: they come on, and give way to a whole one later.
  opens(); probed = 1; track(&subs[1], "eng", "Signs & Songs", 0);
  subtitleAuto(8000); assert(subtitleActive() == 1);
  addon("en"); subtitleAuto(9000); assert(subExternal == 2);

  // A source that never gets far ahead: its languages are read at 10 s.
  opens(); buffer = 8;
  subtitleAuto(8000); subtitleAuto(17000); assert(!probes);
  subtitleAuto(18000); assert(probes == 1);

  // Subtitles in the film's own language, which is not known yet.
  opens(); theProbeReturns(); lang_local_subtitle("~"); lang_original_wait();
  subtitleAuto(8000); assert(subAuto == 1);
  lang_set_original("en"); subtitleAuto(8016); assert(subtitleActive() == 1);

  // OK on "Off" with nothing on is not a wish for this title; turning one off is.
  opens(); tracks_pick(-1); assert(!stored[0] && !subAuto);
  opens(); theProbeReturns(); subtitleAuto(8000); tracks_pick(-1); assert(!strcmp(stored, "none"));
  // No subtitle wanted, none turned on.
  opens(); theProbeReturns(); lang_local_subtitle("off"); subtitleAuto(8000); assert(subtitleActive() < 0 && !subAuto);

  // Audio: "Original" found out after the film opened.
  opens(); lang_local_audio("~"); lang_original_wait();
  audioAutoStep(9000); assert(audioNow == 0);
  lang_set_original("en"); audioAutoStep(9000); assert(audioNow == 1);
  // The viewer was faster: the app leaves it.
  opens(); lang_original_wait(); audioAutoStep(9000);
  tracks_pick_audio(0); lang_set_original("en"); audioAutoStep(9000); assert(audioNow == 0);
  // Another file under the same film is judged again.
  audioNow = 0; tracks_new_source(); audioAutoStep(9000); assert(audioNow == 1);

  // The TV knows no language of the tracks: the file's header is read, once it can be, and
  // the pick follows (Harry Potter, 2026-12-25: two dubs before the original).
  opens(); lang_local_audio("~"); lang_set_original("en");
  track(&audio[0], "", "Track", 0); track(&audio[1], "", "Track", 0); track(&audio[2], "", "Track", 0); nAudio = 3;
  audioAutoStep(9000); audioAutoStep(12000); assert(!probes && audioNow == 0);
  buffer = 8; audioAutoStep(12016); assert(probes == 1);
  probed = 1; track(&audio[0], "rus", "Russian", 0); track(&audio[1], "ukr", "Ukrainian", 0); track(&audio[2], "eng", "English", 0);
  audioAutoStep(12500); assert(audioNow == 2);
  // Only names, no languages at all.
  opens(); lang_set_original("en"); track(&audio[0], "", "Russian  5.1", 0); track(&audio[1], "", "English  5.1", 0);
  audioAutoStep(9000); assert(audioNow == 1);
  // Nobody knows what language the title was made in: the file does.
  opens(); lang_set_original(""); track(&audio[0], "ru", "Russian", 0); track(&audio[1], "en", "English", 0); audio[1].original = 1;
  audioAutoStep(9000); assert(audioNow == 1 && !tracks_audio_missing(9600));
  // Without that word it is left alone, and nothing is called missing.
  opens(); lang_set_original(""); audio[1].original = 0;
  audioAutoStep(9000); assert(audioNow == 0 && !tracks_audio_missing(9600));
  // The known language goes before the file's word.
  opens(); lang_set_original("en"); audio[0].original = 1; audioAutoStep(9000); assert(audioNow == 1);
  // A new load of the same file starts at the first track again.
  nAudio = 0; audioAutoStep(9100); audioNow = 0; nAudio = 2; audioAutoStep(9200); assert(audioNow == 1);

  // No audio in the wanted language: told once per file, and only when it is sure.
  opens(); lang_set_original("en"); track(&audio[0], "ru", "Russian", 0); track(&audio[1], "uk", "Ukrainian", 0);
  audioAutoStep(9000); assert(!tracks_audio_missing(9400));
  { const char *l = tracks_audio_missing(9600); assert(l && !strcmp(l, "en")); }
  assert(!tracks_audio_missing(9600));
  tracks_new_source(); audioAutoStep(9000); assert(tracks_audio_missing(9600));
  opens(); lang_set_original("en"); track(&audio[0], "ru", "Russian", 0); track(&audio[1], "", "Track", 0);
  audioAutoStep(9000); assert(!tracks_audio_missing(9600));   // one of them may be it
  opens(); lang_set_original("en"); track(&audio[0], "ru", "Russian", 0); nAudio = 1; tracks_pick_audio(0);
  audioAutoStep(9000); assert(!tracks_audio_missing(9600));   // the viewer chose
  opens(); lang_set_original("en"); track(&audio[0], "ru", "Russian", 0); nAudio = 1; lang_local_audio("*");
  audioAutoStep(9000); assert(!tracks_audio_missing(9600));   // any language will do
  puts("subtitle_auto: ok");
  return 0;
}
