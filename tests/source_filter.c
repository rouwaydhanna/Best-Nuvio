// "Hide bad sources" (Roro, 2026-12-23): no cinema recordings, nothing with fewer
// than 3 seeders, and fewer than 3 good sources counts as none. The rules
// (source_filter.c), the list the app plays from (stream_set_found) and the words
// the empty sheet and the error card use. The replies go through the real parser.
#include "source_filter.h"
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

    // --- and off: everything the add-ons sent
    settings(dir, 0);
    listed("switched off", l, 2, 1, 2);
    reason("switched off", NULL); }

  if (failures) return 1;
  puts("source_filter: ok");
  return 0;
}
