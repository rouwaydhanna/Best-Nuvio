// "Hide bad sources" (Roro, 2026-12-23): no cinema recordings, nothing with fewer
// than 3 seeders, and fewer than 3 good sources counts as none. The rules
// (source_filter.c), the list the app plays from (stream_set_found) and the words
// the empty sheet and the error card use. The replies go through the real parser.
//
// Fakes (Roro, 2026-12-25, "Werwulf" on the day it opened): what the add-ons had for it
// and for others that week, word for word; whether a film is out (home_release.c, with a
// pretend TMDB); the length that gives the rest away, and what is remembered of it.
#include "source_filter.h"
#include "home_release.h"
#include "fake_sources.h"
#include "source_notice.h"
#include "data.h"
#include "settings.h"
#include "debrid.h"
#include "lang.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int failures;
static void cam(const char *t, int expected) {
  if (source_text_cam(t) == expected) return;
  printf("FAILED cam: \"%s\" should be %d\n", t, expected);
  failures++;
}

// One stream per line: name, title. Real add-on shapes (Torrentio's 👤).
static Stream *reply(const char *lines[][2], int n) {
  static char json[16384];
  size_t k = (size_t)snprintf(json, sizeof json, "{\"streams\":[");
  Stream *l = NULL;
  int i, got;
  for (i = 0; i < n; i++)
    k += (size_t)snprintf(json + k, sizeof json - k,
      "%s{\"name\":\"%s\",\"title\":\"%s\",\"url\":\"https://x.invalid/%d.mkv\"}",
      i ? "," : "", lines[i][0], lines[i][1], i);
  snprintf(json + k, sizeof json - k, "]}");
  got = stream_extract(json, "Fixture", &l);
  assert(got == n);
  return l;
}

static void settings(const char *dir, int hides) {
  char path[512];
  FILE *f;
  snprintf(path, sizeof path, "%s/ajustes.txt", dir);
  f = fopen(path, "w"); assert(f);
  fprintf(f, "hideBadSourcesLocal %d\nidioma 1\n", hides ? 0 : 1);   // a switch: 0 is on
  fclose(f);
  settings_dir(dir);
  assert(settings_hide_bad_sources() == hides);
}

static void reason(const char *what, const char *expected) {
  char m[160] = "";
  int has = stream_reason_hidden(m, sizeof m);
  if (has == (expected != NULL) && (!expected || !strcmp(m, expected))) return;
  printf("FAILED %s: got \"%s\", expected \"%s\"\n", what, m, expected ? expected : "(nothing)");
  failures++;
}

static void listed(const char *what, const char *lines[][2], int n, int complete, int expected) {
  Stream *l = reply(lines, n);
  int got = stream_set_found(l, n, complete);
  if (got != expected || stream_n() != expected) {
    printf("FAILED %s: %d listed (%d returned), expected %d\n", what, stream_n(), got, expected);
    failures++;
  }
  free(l);
}

// --- fakes --------------------------------------------------------------------
#define TORRENT(seeds, gb) "\\n\xf0\x9f\x91\xa4 " seeds " \xf0\x9f\x92\xbe " gb " GB \xe2\x9a\x99\xef\xb8\x8f TorrentGalaxy"
#define NAMED(file) "\",\"behaviorHints\":{\"filename\":\"" file "\"},\"x\":\""
static void is(const char *what, int got, int expected) {
  if (got == expected) return;
  printf("FAILED %s: %d, expected %d\n", what, got, expected);
  failures++;
}
static int lure(const char *title, const char *file) {
  Stream s;
  memset(&s, 0, sizeof s);
  snprintf(s.title_text, sizeof s.title_text, "%s", title);
  snprintf(s.file, sizeof s.file, "%s", file);
  return source_is_lure(&s);
}
static int trailer(const char *title) {
  Stream s;
  memset(&s, 0, sizeof s);
  snprintf(s.title_text, sizeof s.title_text, "%s", title);
  return source_is_trailer(&s);
}
static int small(int height, long mb, int minutes) {
  Stream s;
  memset(&s, 0, sizeof s);
  s.height_px = height; s.sizeMB = mb;
  return source_too_small(&s, minutes);
}

// TMDB as it answers: the find by IMDb id, then the film.
static int asked;
static const char *film;
static char *tmdb(const char *url, int seconds) {
  (void)seconds;
  asked++;
  if (strstr(url, "/find/")) return strdup("{\"movie_results\":[{\"id\":77,\"title\":\"A Film\"}],\"tv_results\":[]}");
  assert(strstr(url, "/movie/77?") && strstr(url, "release_dates"));
  return film ? strdup(film) : NULL;
}
// A film whose running time nobody knows is asked about in the background: let it finish,
// so that what this test asks itself comes after.
static void target(const char *id) { stream_set_target(id); usleep(60000); }
static char *release(const char *cinema, const char *more, const char *providers) {
  static char b[2048];
  snprintf(b, sizeof b, "{\"id\":77,\"release_date\":\"%s\",\"runtime\":121,\"status\":\"Released\",\"release_dates\":{\"results\":["
    "{\"iso_3166_1\":\"US\",\"release_dates\":[{\"certification\":\"R\",\"release_date\":\"%sT00:00:00.000Z\",\"type\":3}%s]}]},"
    "\"watch/providers\":{\"results\":{%s}}}", cinema, cinema, more, providers);
  return b;
}
static void early(const char *what, const char *body, int expected) {
  int minutes = -5;
  is(what, home_release_read(body, "2026-12-25", &minutes), expected);
}
static void homeReleases(void) {
  int minutes;
  early("in cinemas since today", release("2026-12-25", "", ""), 1);
  early("in cinemas, with a date for home", release("2026-11-20",
    ",{\"release_date\":\"2027-02-01T00:00:00.000Z\",\"type\":4}", ""), 1);
  early("in cinemas, shops take orders", release("2026-11-20", "", "\"US\":{\"buy\":[{\"provider_id\":2}]}"), 1);
  early("digital since last week", release("2026-10-01", ",{\"release_date\":\"2026-12-18T00:00:00.000Z\",\"type\":4}", ""), 0);
  early("on a service", release("2026-11-20", "", "\"US\":{\"link\":\"x\",\"flatrate\":[{\"provider_id\":8}]}"), 0);
  early("on a service, written with spaces", "{\"release_date\": \"2026-11-20\", \"status\": \"Released\", \"watch/providers\": {\"results\": "
    "{\"US\": {\"flatrate\": [ {\"provider_id\": 8}]}}}}", 0);
  early("to rent", release("2026-11-20", "", "\"US\":{\"rent\":[{\"provider_id\":2}]}"), 0);
  early("an old one nobody wrote down", release("2026-02-01", "", ""), 0);
  early("still being made", "{\"id\":7,\"release_date\":\"\",\"status\":\"Post Production\",\"runtime\":0}", 1);
  early("not an answer", "{\"success\":false,\"status_code\":34}", -1);
  early("nothing", NULL, -1);
  home_release_read(release("2026-12-25", "", ""), "2026-12-25", &minutes);
  is("running time", minutes, 121);

  home_release_test(tmdb, "k");
  film = release("2006-10-20", "", "");
  is("not asked yet", home_release_early("tt1"), -1);
  home_release_ask("tt1");
  is("out", home_release_early("tt1"), 0);
  is("its minutes", home_release_minutes("tt1"), 121);
  home_release_ask("tt1"); home_release_ask("tt1");
  is("asked once", asked, 2);
  home_release_ask("addon:77");
  is("only IMDb ids are asked", asked, 2);
  film = NULL;
  home_release_ask("tt2"); home_release_ask("tt2");
  is("no answer is unknown", home_release_early("tt2"), -1);
  is("and not asked again at once", asked, 4);
}

static void wrongLength(void) {
  is("Werwulf's fakes", source_fake_for_good(171, 121, 0), 1);
  is("not known yet", source_wrong_length(0, 121, 0), 0);
  is("the film", source_wrong_length(7250, 121, 0), 0);
  is("a shorter cut", source_wrong_length(90 * 60, 121, 0), 0);
  is("the first of two files", source_wrong_length(61 * 60, 121, 0), 0);
  is("a long film's first half", source_wrong_length(45 * 60, 230, 0), 0);
  is("a sample of half an hour", source_wrong_length(30 * 60, 121, 0), 1);
  is("a service's notice", source_wrong_length(118, 121, 0), 1);
  is("...which may play tomorrow", source_fake_for_good(118, 121, 0), 0);
  is("a short film", source_wrong_length(9 * 60, 9, 0), 0);
  is("a very short one", source_wrong_length(100, 2, 0), 0);
  is("a short one with a wrong running time", source_wrong_length(11 * 60, 30, 0), 0);
  is("running time unknown", source_wrong_length(171, 0, 0), 0);
  is("a clip, running time unknown", source_wrong_length(20, 0, 0), 0);
  is("an episode", source_wrong_length(44 * 60, 60, 1), 0);
  is("a short episode of an hour's show", source_wrong_length(14 * 60, 60, 1), 0);
  is("a fake episode", source_wrong_length(171, 45, 1), 1);
  is("a cartoon of 11 minutes", source_wrong_length(11 * 60, 23, 1), 0);
}

static void fakes(void) {
  is("readme.mkv", lure("Werwulf.2026.1080p.WEB.h264-SYNCOPY", "readme.mkv"), 1);
  is("with its folder", lure("Werwulf.2026.1080p.WEB.h264-KOGi", "readme/README.mkv"), 1);
  is("dat/video.mkv", lure("Film.2025.1080p.WEB-DL\ndat/video.mkv", "video.mkv"), 1);
  is("video.mkv alone", lure("Film.2025.1080p.WEB-DL", "video.mkv"), 0);
  is("sample.mkv", lure("Film.2025.1080p.WEB-DL", "sample.mkv"), 1);
  is("a film called Trailer", lure("Trailer.2019.1080p.WEB-DL", "Trailer.mkv"), 0);
  is("a film called Codec", lure("Codec 2021 720p", "codec.mp4"), 0);
  is("the film's own name", lure("Movie.2026.1080p.WEB-DL", "Movie.2026.1080p.WEB-DL.mkv"), 0);
  is("no file name", lure("Movie.2026.1080p.WEB-DL", ""), 0);
  is("232 MB of film", small(1080, 232, 121), 1);
  is("4K in 500 MB", small(2160, 500, 121), 1);
  is("a small encode", small(1080, 700, 100), 0);
  is("a small 480p", small(480, 180, 100), 0);
  is("size unknown", small(1080, 0, 121), 0);
  is("minutes unknown", small(1080, 100, 0), 0);

  // "Werwulf" on 2026-12-25, as Torrentio had it. Nobody had to be asked.
  { const char *l[][2] = {
      { "Torrentio\\n1080p", "Werwulf.2026.1080p.WEB.h264-SYNCOPY\\nreadme/readme.mkv" TORRENT("48", "1.86") NAMED("readme.mkv") },
      { "Torrentio\\n1080p", "Werwulf.2026.1080p.WEB.h264-KOGi\\nreadme/readme.mkv" TORRENT("27", "1.56") NAMED("readme.mkv") } };
    film = NULL;
    target("tt35514121");
    listed("Werwulf", l, 2, 1, 0);
    reason("Werwulf", "Every source found so far is a fake"); }
  // The same day TMDB says it is only in cinemas: that is the better reason, and the four
  // that sound right are not believed.
  { const char *l[][2] = {
      { "Torrentio\\n1080p", "Werwulf.2026.1080p.WEB.h264-SYNCOPY\\nreadme/readme.mkv" TORRENT("48", "1.86") NAMED("readme.mkv") },
      { "Torrentio\\n1080p", "Werwulf (2026) (1080P)" TORRENT("300", "2.1") },
      { "Torrentio\\n1080p", "Werwulf.2026.1080p.WEB-DL.A" TORRENT("48", "4.8") },
      { "Torrentio\\n1080p", "Werwulf.2026.1080p.WEB-DL.B" TORRENT("48", "5.8") },
      { "Torrentio\\n1080p", "Werwulf.2026.1080p.WEB-DL.C" TORRENT("48", "6.8") },
      { "Torrentio\\n4k", "Werwulf.2026.2160p.WEB-DL.D" TORRENT("48", "16.8") },
      { "Torrentio\\n4k", "Werwulf.2026.2160p.WEB-DL.E" TORRENT("48", "18.8") } };
    film = release("2099-01-01", "", "");         // stays "not yet" whatever today is
    target("tt35514120");
    home_release_ask("tt35514120");
    listed("only in cinemas", l, 7, 1, 0);
    reason("only in cinemas", "Still only in cinemas, no real copy is out yet"); }
  { static char names[SOURCE_MIN_EARLY][80];
    const char *l[SOURCE_MIN_EARLY][2];
    for (int i = 0; i < SOURCE_MIN_EARLY; i++) {
      snprintf(names[i], sizeof names[i], "Werwulf.2026.1080p.WEB-DL.%c" "\\n\xf0\x9f\x91\xa4 48 \xf0\x9f\x92\xbe %d.8 GB", 'A' + i, 4 + i);
      l[i][0] = "Torrentio\\n1080p"; l[i][1] = names[i];
    }
    listed("one short of a leak", l, SOURCE_MIN_EARLY - 1, 1, 0);
    listed("a leak that everybody has", l, SOURCE_MIN_EARLY, 1, SOURCE_MIN_EARLY); }
  film = NULL;
  // Nobody knows, but the list does: recordings, and one that says nothing.
  { const char *l[][2] = {
      { "Torrentio\\n1080p", "Doomsday 2026 1080p HDTS" TORRENT("2000", "4") }, { "Torrentio\\n1080p", "Doomsday 2026 HDCAM" TORRENT("900", "3") },
      { "Torrentio\\n720p", "Doomsday 2026 CAMRip" TORRENT("500", "2") }, { "Torrentio\\n1080p", "Doomsday (2026) (1080P)" TORRENT("90", "3") },
      { "Torrentio\\n1080p", "Doomsday 2026 [1080p] x264" TORRENT("80", "3.5") }, { "Torrentio\\n720p", "Doomsday.2026.720p" TORRENT("70", "2.5") } };
    target("tt5");
    listed("recordings in disguise", l, 6, 1, 0);
    target("tt5:1:2");
    listed("an episode is not judged so", l, 6, 1, 3); }
  // "Dune: Part Three" on 2027-01-01, two weeks in cinemas: ten sources on Roro's TV, a
  // teaser trailer first, and a card in Tonight. Torrentio's own answer of that day, and the
  // bait again as Comet has it, with the torrent's name for the file's.
  {
    #define BAIT(h) "0123456789abcdef0123456789abcdef0123456" h
    #define AT(h) "\",\"url\":\"https://x.invalid/" BAIT(h) "/a\",\"x\":\""
    #define COMET(name, h) { "[TB] Comet 1080p", name TORRENT("330", "1.35") NAMED(name) AT(h) }
    const char *l[][2] = {
      { "Torrentio\\n4k", "Dune Part 3 (2026) Official Teaser Trailer - Ultra HD [4K] ProRes" TORRENT("3", "9.73")
        NAMED("Dune Part 3  (2026) Official Teaser Trailer - Ultra HD [4K] ProRes.mov") },
      { "Torrentio\\n1080p", "Dune: Part Three (2026) (1080P)" TORRENT("765", "4.65") },
      { "Torrentio\\n1080p", "DUNE: PART THREE (2026) 1080p HC DCPRip AAC5 1 [PT-BR Dub]" TORRENT("423", "8.26") },
      { "Torrentio\\n1080p", "Dune: Part Three (2026) (1080P) - V2" TORRENT("283", "4.91") },
      { "Torrentio\\n1080p", "DUNE: PART THREE (2026) 1080p HC DCPRip AAC5 1 [Ukr Dub]" TORRENT("5", "4.56") },
      { "Torrentio\\n1080p", "Dune Part Three (2026) (1080P)" TORRENT("5", "4.43") },
      { "Torrentio\\n1080p", "DUNE: PART THREE (2026) 1080p WEB-DL [PT-BR Dub]" TORRENT("0", "8.28") },
      { "Torrentio\\n1080p", "Dune.Part.Three.2026.1080p.WEB.h264-KOGi\\nreadme/readme.mkv" TORRENT("330", "1.35") NAMED("readme.mkv") AT("1") },
      { "Torrentio\\n1080p", "Dune.Part.Three.2026.1080p.WEB.h264-FLUX\\nreadme/readme.mkv" TORRENT("105", "1.39") NAMED("readme.mkv") AT("2") },
      { "Torrentio\\n1080p", "Dune.Part.Three.2026.1080p.WEB.H264-ETHEL\\nreadme/readme.mkv" TORRENT("54", "1.51") NAMED("readme.mkv") AT("3") },
      COMET("Dune.Part.Three.2026.1080p.WEB.h264-KOGi", "1"), COMET("Dune.Part.Three.2026.1080p.WEB.h264-FLUX", "2"),
      COMET("Dune.Part.Three.2026.1080p.WEB.H264-ETHEL", "3"),
      { "Torrentio\\nTeleCine", "Dune.Part.Three.2026.Pm.TELECINE.1080p" TORRENT("217", "7.2") },
      { "Torrentio\\nCAM", "Dune: Part Three (2026) 1080p CAMRip DUBLADO PT-BR" TORRENT("204", "4.19") },
      { "Torrentio\\nCAM", "Dune Part Three 2026 1080p CAM x264-DKS" TORRENT("43", "7.65") } };
    enum { N = sizeof l / sizeof *l };
    Stream *all = reply(l, N);
    is("none of Dune's is a real copy", source_home_copies(all, N, N), 0);
    is("its recordings", source_cams(all, N, N), 3);
    free(all);
    film = NULL;
    target("tt31378509");
    listed("Dune, nobody could say", l, N, 1, 0);
    reason("Dune, nobody could say", "Still only in cinemas, no real copy is out yet");
    film = release("2099-01-01", "", "");
    target("tt31378510");
    home_release_ask("tt31378510");
    listed("Dune, only in cinemas", l, N, 1, 0);
    film = release("2006-10-20", "", "");
    target("tt31378511");
    home_release_ask("tt31378511");
    listed("Dune, somebody says it is out", l, N, 1, 0);
    film = NULL; }
  is("a trailer", trailer("Film (2026) Official Trailer 4K"), 1);
  is("a teaser behind the year", trailer("Film.2026.Teaser.1080p.mkv"), 1);
  is("a film with its trailer", trailer("Film (2010) 1080p BluRay + Trailer"), 0);
  is("a film called so", trailer("Trailer Park Boys The Movie 2006 1080p"), 0);
  is("any film", trailer("Film.2026.1080p.WEB-DL.mkv"), 0);
  // Three rows, one torrent: the add-ons repeat each other. The hash is in the link of a
  // debrid source (a made-up one), or the file has the same name and size.
  { Stream s[3];
    SourceHidden h;
    char hash[41];
    int i;
    memset(s, 0, sizeof s); memset(&h, 0, sizeof h);
    snprintf(s[0].url, sizeof s[0].url, "https://torrentio.invalid/resolve/torbox/0f0f-key/0123456789abcdef0123456789abcdef01234567/null/0/a.mkv");
    snprintf(s[1].url, sizeof s[1].url, "https://comet.invalid/x/playback/0123456789ABCDEF0123456789ABCDEF01234567/n/n/n?name=b");
    snprintf(s[2].infoHash, sizeof s[2].infoHash, "0123456789abcdef0123456789abcdef01234567");
    source_hash(&s[1], hash);
    is("the hash in a link", strcmp(hash, "0123456789abcdef0123456789abcdef01234567"), 0);
    is("one torrent three times", source_enough(s, 3, &h), 0);
    s[1].url[60] = '7'; s[2].infoHash[0] = 'f';
    is("three torrents", source_enough(s, 3, &h), 1);
    snprintf(s[0].url, sizeof s[0].url, "https://x.invalid/0123456789abcdef0123456789abcdef0123456789");
    source_hash(&s[0], hash);
    is("a longer key is not a hash", hash[0], 0);
    for (i = 0; i < 3; i++) { memset(&s[i], 0, sizeof s[i]); snprintf(s[i].file, sizeof s[i].file, "Movie.2024.mkv"); s[i].sizeMB = 4000 + i; }
    is("one file three times", source_enough(s, 3, &h), 0);
    s[1].sizeMB = 9000; s[2].sizeMB = 14000;
    is("three sizes", source_enough(s, 3, &h), 1); }

  // Found out by playing it: gone from the list, not listed again for that title, and
  // what is kept of it is a number.
  { const char *l[][2] = {
      { "Torrentio", "Movie.2024.2160p.WEB-DL.X" TORRENT("90", "14") }, { "Torrentio", "Movie.2024.1080p.WEB-DL.Y" TORRENT("50", "4") },
      { "Torrentio", "Movie.2024.1080p.WEB-DL.Z" TORRENT("40", "5") }, { "Torrentio", "Movie.2024.720p.WEB-DL.W" TORRENT("30", "2") } };
    unsigned gen;
    Stream bad;
    char *kept;
    target("tt7");
    listed("four", l, 4, 1, 4);
    bad = *stream_item(0);
    is("new to us", fake_sources_has("tt7", &bad), 0);
    fake_sources_add("tt7", &bad);
    stream_prefer(2); stream_auto_delete(0); stream_auto_delete(3); gen = stream_list_gen();
    stream_remove(0);
    is("three left", stream_n(), 3);
    is("the first is the next one", strstr(stream_item(0)->title_text, "1080p.WEB-DL.Y") != NULL, 1);
    is("the preferred one moved up", stream_preferred(), 1);
    is("a refused one too", stream_auto_delete(2), 0);
    is("not the one that took its place", stream_auto_delete(0), 1);
    is("checks under way are void", stream_list_gen() != gen, 1);
    stream_remove(9);
    listed("the next search", l, 4, 1, 3);
    target("tt8");
    listed("another title", l, 4, 1, 4);
    kept = data_read("fake-sources.txt");
    is("only a number is kept", kept && strlen(kept) < 40 && !strstr(kept, "invalid") && !strstr(kept, "Movie"), 1);
    free(kept); }
  stream_set_target("");
}

// The clip an add-on plays when the debrid service hasn't got the file. The addresses are
// Torrentio's, asked for on 2026-12-25, and the ones seen on the TV before.
static void notices(void) {
#define T "https://torrentio.strem.fun/videos/"
  is("couldn't open", source_notice(T "failed_opening_v3.mp4"), NOTICE_FAILED);
  is("download failed", source_notice(T "download_failed_v3.mp4"), NOTICE_FAILED);
  is("unexpected", source_notice(T "failed_unexpected_v3.mp4"), NOTICE_FAILED);
  is("downloading", source_notice(T "downloading_v3.mp4"), NOTICE_LOADING);
  is("taken down", source_notice(T "failed_infringement_v3.mp4"), NOTICE_GONE);
  is("rar", source_notice(T "failed_rar_v3.mp4"), NOTICE_GONE);
  is("no access", source_notice(T "failed_access_v3.mp4"), NOTICE_ACCOUNT);
  is("limits", source_notice(T "limits_exceeded_v2.mp4"), NOTICE_ACCOUNT);
  is("blocked", source_notice(T "blocked_access_v2.mp4"), NOTICE_ACCOUNT);
  is("the next version", source_notice(T "failed_opening_v12.mp4?x=1"), NOTICE_FAILED);
  is("a new one of theirs", source_notice(T "failed_moon_v1.mp4"), NOTICE_FAILED);
  is("Debridio's", source_notice("https://a.b/c/downloading.mp4"), NOTICE_LOADING);
  is("Debridio's numbers", source_notice("https://static.debridio.com/scraperV2/500.mp4"), NOTICE_OTHER);
  is("ElfHosted's", source_notice("https://slate.elfhosted.com/x.mp4"), NOTICE_OTHER);
  is("AIOStreams'", source_notice("https://aio.x/static/slate.mp4"), NOTICE_OTHER);
  is("a film", source_notice("https://cdn.real-debrid.com/d/ABC/filme.mkv"), NOTICE_NONE);
  is("a film with such a name", source_notice("https://cdn.x/d/ABC/Failed.Opening.2024.1080p.mp4"), NOTICE_NONE);
  is("one that begins like it", source_notice("https://cdn.x/d/ABC/failed_state.mp4"), NOTICE_NONE);
  is("a folder called so", source_notice("https://cdn.x/downloading.mp4/film.mkv"), NOTICE_NONE);
  is("nothing", source_notice(NULL) + source_notice("") + source_notice("https://a.b/"), NOTICE_NONE);
#undef T
  is("Harry Potter, 6.7 GB in 30 s", source_notice_by_size(30, 6860), 1);
  is("the same in two minutes", source_notice_by_size(118, 6860), 1);
  is("a short of 40 MB", source_notice_by_size(100, 40), 0);
  is("a short in 4K", source_notice_by_size(100, 900), 0);
  is("size not known", source_notice_by_size(30, 0), 0);
  is("an episode", source_notice_by_size(44 * 60, 60000), 0);
  is("nothing to ask", source_notice_look("/home/film.mkv") + source_notice_look(NULL), NOTICE_NONE);
  is("known by its own address", source_notice_look("https://x.invalid/videos/failed_rar_v3.mp4"), NOTICE_GONE);
  source_notice_learn("https://x.invalid/1", NOTICE_FAILED);
  is("asked before", source_notice_look("https://x.invalid/1"), NOTICE_FAILED);

  // Harry Potter S1E1: the recommended one played the clip. It goes behind the others, now
  // and in the next search, until it has been seen to play.
  { const char *l[][2] = {
      { "[TB+] Torrentio\\n4k DV", "Harry.Potter.S01E01.2160p.HMAX.WEB-DL.DDP5.1.Atmos.DV.HDR.H.265-FLUX" TORRENT("1267", "6.7") },
      { "[TB+] Torrentio\\n4k", "Harry.Potter.S01E01.2160p.HMAX.WEB-DL.DDP5.1.HDR.H.265-NTb" TORRENT("210", "5.9") },
      { "[TB+] Torrentio\\n1080p", "Harry.Potter.S01E01.1080p.WEB-DL.DDP5.1.H.264-NTb" TORRENT("90", "3.1") } };
    char *kept;
    unsigned shown;
    target("tt9:1:1");
    listed("three", l, 3, 1, 3);
    is("the best one", stream_auto(), 0);
    is("nobody has tried any", stream_last_notice(), NOTICE_NONE);
    shown = stream_shown_gen();
    stream_mark_trouble(0, NOTICE_FAILED);
    is("said on its row", stream_shown_gen() != shown, 1);
    is("not the best one now", stream_auto(), 1);
    is("why nothing played", stream_last_notice(), NOTICE_FAILED);
    is("not a fake", fake_sources_has("tt9:1:1", stream_item(0)), 0);
    listed("the next search", l, 3, 1, 3);
    is("still behind", stream_auto(), 1);
    is("the reason starts again", stream_last_notice(), NOTICE_NONE);
    stream_mark_trouble(1, NOTICE_LOADING);
    is("still downloading = not cached", stream_item(1)->outsideCache, 1);
    is("the third", stream_auto(), 2);
    stream_mark_trouble(2, NOTICE_ACCOUNT);
    is("the account is not the source's fault", stream_item(2)->trouble, NOTICE_NONE);
    target("tt9:1:2");
    listed("the next episode", l, 3, 1, 3);
    is("knows nothing against it", stream_auto(), 0);
    target("tt9:1:1");
    listed("the first again", l, 3, 1, 3);
    stream_mark_trouble(0, NOTICE_NONE);
    stream_mark_trouble(1, NOTICE_NONE);
    is("played after all", stream_auto(), 0);
    is("and cached", stream_item(1)->outsideCache, 0);
    kept = data_read("fake-sources.txt");
    is("forgotten", kept && !strstr(kept, "wait"), 1);
    free(kept);
    // The first failure can pass at once and is forgotten after ten minutes, the second one of
    // a day after six hours.
    { char *was;
      fake_sources_set_trouble("tt9:1:1", stream_item(0), NOTICE_FAILED);
      fake_sources_set_trouble("tt9:1:1", stream_item(0), NOTICE_FAILED);
      is("twice in a minute is once", fake_sources_trouble("tt9:1:1", stream_item(0)), NOTICE_FAILED);
      was = data_read("fake-sources.txt");
      is("and says so", was && strstr(was, "wait 1 ") != NULL, 1);
      free(was);
      fake_sources_set_trouble("tt9:1:1", stream_item(0), NOTICE_NONE); }
    // A fake stays a fake, whatever it is said to be later.
    fake_sources_add("tt9:1:1", stream_item(2));
    fake_sources_set_trouble("tt9:1:1", stream_item(2), NOTICE_FAILED);
    is("still a fake", fake_sources_has("tt9:1:1", stream_item(2)), 1);
    is("and nothing else", fake_sources_trouble("tt9:1:1", stream_item(2)), NOTICE_NONE); }
  stream_set_target("");
}

#define SEEDS(n) "\\n\xf0\x9f\x91\xa4 " n " \xf0\x9f\x92\xbe 8 GB"
int main(void) {
  char dir[] = "/tmp/nuvio-source-filter-XXXXXX";
  assert(mkdtemp(dir));

  cam("Movie.2026.1080p.HDCAM.x264-GRP", 1);
  cam("Movie 2026 HDTS 1080p", 1);
  cam("Movie.2026.HQCAM.1080p", 1);
  cam("Movie.2026.CAMRip.XviD", 1);
  cam("Movie 2026 1080p TeleSync x264", 1);
  cam("Movie.2026.TELECINE.720p", 1);
  cam("Movie.2026.1080p.TS.x264-GRP", 1);
  cam("Movie.2026.HDTC.1080p", 1);
  cam("Movie.2026.Hindi.PreDVDRip.x264", 1);
  cam("Torrentio\nCAM", 1);
  cam("Movie.2026.CAM.1080p", 1);
  cam("Movie CAM 2026", 1);
  cam("Movie.2026.cam.xvid", 1);
  // Not recordings.
  cam("", 0);
  cam("Movie.2026.2160p.WEB-DL.DV.HDR.DDP5.1.Atmos", 0);
  cam("Movie.2026.1080p.BluRay.DTS.x264", 0);
  cam("Movie.2026.1080p.BluRay.x264-TC", 0);
  cam("Show.S01E02.1080p.HDTV.H264.TS", 0);
  cam("Movie.2026.1080p.mkv.ts", 0);
  cam("Camelot.2011.1080p", 0);
  cam("Its.Complicated.2009.1080p.BluRay", 0);
  // The film called Cam (2018).
  cam("Cam.2018.1080p.NF.WEB-DL.DDP5.1", 0);
  cam("CAM.2018.1080p.NF.WEB-DL.DDP5.1", 0);
  cam("CAM (2018) 1080p", 0);
  cam("CAM.2018.HDCAM", 1);

  // --- the list, with the switch on
  settings(dir, 1);
  { const char *l[][2] = {
      { "Torrentio\\n4k", "Movie.2026.2160p.WEB-DL.mkv" SEEDS("40") },
      { "Torrentio\\n1080p", "Movie.2026.1080p.HDTS.mkv" SEEDS("900") },
      { "Torrentio\\n1080p", "Movie.2026.1080p.WEB-DL.mkv" SEEDS("3") },
      { "Torrentio\\n1080p", "Movie.2026.1080p.WEBRip.mkv" SEEDS("2") },
      { "Torrentio\\n720p", "Movie.2026.720p.WEB-DL.mkv" SEEDS("0") },
      { "Debrid\\n1080p", "Movie.2026.1080p.BluRay.mkv" },
    };
    listed("three good ones stay", l, 6, 1, 3);
    assert(strstr(stream_item(0)->title_text, "2160p.WEB-DL"));
    assert(stream_item(1)->seeders == 3);         // exactly 3 is enough
    assert(!stream_item(2)->hasSeeders);           // no count is not zero
    reason("a list that has sources gives no reason", NULL);
    listed("two good ones are none", l, 5, 1, 0);
    reason("two", "Only 2 good sources found, too few to trust");
    listed("one good one is none", l, 2, 1, 0);
    reason("one", "Only 1 good source found, too few to trust");
    // The plugins are still answering: nothing listed, nothing said.
    listed("two so far", l, 5, 0, 0);
    reason("two so far", NULL);
    listed("three so far play at once", l, 6, 0, 3);
    // A choice by hand, a channel, a portal: never filtered.
    { Stream *s = reply(l, 2); stream_set_list(s, 2); assert(stream_n() == 2); free(s); } }
  { const char *l[][2] = {
      { "Torrentio\\nCAM", "Movie 2026 HDCAM" SEEDS("900") },
      { "Torrentio\\nTeleSync", "Movie 2026 TS" SEEDS("1") } };
    listed("only recordings", l, 2, 1, 0);
    reason("only recordings", "Only cinema recordings (CAM) so far"); }
  { const char *l[][2] = {
      { "Torrentio\\n1080p", "Movie.2026.1080p.WEB-DL" SEEDS("1") },
      { "Torrentio\\n4k", "Movie.2026.2160p.WEB-DL" SEEDS("0") } };
    listed("only unseeded", l, 2, 1, 0);
    reason("only unseeded", "Every source has fewer than 3 seeders"); }
  { const char *l[][2] = {
      { "Torrentio\\n1080p", "Movie.2026.1080p.WEB-DL" SEEDS("1") },
      { "Torrentio\\nCAM", "Movie 2026 HDCAM" SEEDS("900") } };
    listed("both kinds", l, 2, 1, 0);
    reason("both kinds", "Only cinema recordings and sources with fewer than 3 seeders");
    assert(stream_set_found(NULL, 0, 1) == 0);
    reason("the add-ons had nothing", NULL);

    setenv("NUVIO_DADOS", dir, 1);
    data_start(NULL);
    homeReleases();
    wrongLength();
    fakes();
    notices();

    // --- and off: everything the add-ons sent
    settings(dir, 0);
    listed("switched off", l, 2, 1, 2);
    reason("switched off", NULL); }

  fflush(stdout);
  if (failures) return 1;
  puts("source_filter: ok");
  return 0;
}
