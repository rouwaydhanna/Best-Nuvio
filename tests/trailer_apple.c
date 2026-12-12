// Resolves the trailer through Apple's real API (network). No disk.
#include "../src/trailer_apple.h"
#include <stdio.h>
#include <string.h>
#include <unistd.h>
// A real temporary folder: a variant's reduced file is a file, and without it
// trailer_apple_url returns NULL on purpose.
#include <stdlib.h>
char *data_path(char *dst, unsigned size, const char *name_str) { snprintf(dst, size, "/tmp/nuvio-trailerapple-teste/%s", name_str); return dst; }
void data_mark_dirty(int light) { (void)light; }
const char *data_dir(void) { return "/tmp/nuvio-trailerapple-teste"; }
const char *desc_key_tmdb_fallback(void) { return ""; }
int quality = 0;
int settings_trailer_quality(void) { return quality; }
static int wait_(const char *id) { int i; for (i = 0; i < 300 && !trailer_apple_answered(id); i++) usleep(100000); return trailer_apple_answered(id); }
int main(void) {
  const char *u;
  system("rm -rf /tmp/nuvio-trailerapple-teste; mkdir -p /tmp/nuvio-trailerapple-teste");
  trailer_apple_request("tt26581740", "Weapons", "2025 · Terror", 0);
  wait_("tt26581740");
  u = trailer_apple_url("tt26581740");
  if (!u || strncmp(u, "file://", 7) || !strstr(u, "-play.m3u8")) { printf("FAILED: Weapons -> %s\n", u ? u : "nada"); return 1; }
  { FILE *f = fopen(u + 7, "r"); char l[2048]; int inf = 0, uri = 0;
    if (!f) { printf("FAILED: reduced doesn't exist\n"); return 1; }
    while (fgets(l, sizeof l, f)) { if (!strncmp(l, "#EXT-X-STREAM-INF", 17)) inf++; if (!strncmp(l, "http", 4)) uri++; }
    fclose(f);
    if (inf != 1 || uri != 1) { printf("FAILED: reduced with %d variants and %d uris\n", inf, uri); return 1; }
    printf("ok  reduced with one variant\n"); }
  // 720p ceiling: the chosen variant has to fit in 1280 of width.
  quality = 720;
  u = trailer_apple_url("tt26581740");
  { FILE *f = u ? fopen(u + 7, "r") : NULL; char l[2048]; int w = 0;
    while (f && fgets(l, sizeof l, f)) { char *r = strstr(l, "RESOLUTION="); if (r) w = atoi(r + 11); }
    if (f) fclose(f);
    if (w <= 0 || w > 1280) { printf("FAILED: 720 ceiling picked %dpx\n", w); return 1; }
    printf("ok  teto 720p -> %dpx\n", w); }
  quality = 0;
  printf("ok  Weapons 2025 -> %.80s\n", u);
  // Title with an accent and '&': normalization. "Tom & Jerry" (2021).
  trailer_apple_request("tt1361336", "Tom & Jerry", "2021", 0);
  wait_("tt1361336");
  u = trailer_apple_url("tt1361336");
  printf("%s  Tom & Jerry 2021 -> %.60s\n", u ? "ok " : "no", u ? u : "(nothing; acceptable if Apple doesn't have it)");
  // No year: does not search.
  trailer_apple_request("tt0000001", "Weapons", "", 0);
  wait_("tt0000001");
  if (trailer_apple_url("tt0000001")) { printf("FAILED: without a year it shouldn't find\n"); return 1; }
  printf("ok  no year -> nothing\n");
  printf("trailerapple: tudo ok\n");
  return 0;
}
