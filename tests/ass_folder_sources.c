// THE SYSTEM FONTS FOLDER IS NOT ONLY FONTS.
//
// C9 log (1.4.6-dev): "[libass] Error opening memory font 'arib_mrg_v5-10.bin'"
// and similar, one per firmware file in /usr/share/fonts. The app passed the
// whole folder to libass (ass_set_fonts_dir), which reads EVERY file as a font.
// Here: a folder with a real .ttf, a firmware .bin, a .txt, a hidden
// file and a subfolder; only the .ttf may reach libass.
//
//   bash tests/ass_folder_sources.sh
#include "../src/ass_render.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int views;
static char last[128];
static void cb(const char *name_str, const void *d, size_t n, void *u) {
  (void)u;
  assert(ass_render_bytes_are_source(d, n));
  snprintf(last, sizeof last, "%s", name_str);
  views++;
}

static void copy(const char *of, const char *to) {
  FILE *a = fopen(of, "rb"), *b = fopen(to, "wb");
  char buf[65536]; size_t n;
  assert(a && b);
  while ((n = fread(buf, 1, sizeof buf, a)) > 0) assert(fwrite(buf, 1, n, b) == n);
  fclose(a); fclose(b);
}
static void write_(const char *c, const void *d, size_t n) {
  FILE *f = fopen(c, "wb"); assert(f); assert(fwrite(d, 1, n, f) == n); fclose(f);
}

int main(void) {
  const char *tmp = getenv("TMPDIR");
  char dir[512], c[640];
  int ign = -1, n;
  static const unsigned char arib[] = { 0x41, 0x52, 0x49, 0x42, 0x00, 0x05, 0x10, 0xff };
  snprintf(dir, sizeof dir, "%snuvio-ass-pasta-%d", tmp && *tmp ? tmp : "/tmp/", (int)getpid());
  assert(mkdir(dir, 0700) == 0);
  snprintf(c, sizeof c, "%s/InterDisplay-Regular.ttf", dir);
  copy("deploy/app/fonts/InterDisplay-Regular.ttf", c);
  snprintf(c, sizeof c, "%s/arib_mrg_v5-10.bin", dir);  write_(c, arib, sizeof arib);
  snprintf(c, sizeof c, "%s/fonts.conf.txt", dir);      write_(c, "<fontconfig/>", 13);
  snprintf(c, sizeof c, "%s/.oculta.ttf", dir);          write_(c, "\0\1\0\0xxxx", 8);
  snprintf(c, sizeof c, "%s/sub", dir);                  assert(mkdir(c, 0700) == 0);

  assert(ass_render_bytes_are_source("OTTO", 4) && ass_render_bytes_are_source("ttcf", 4));
  assert(!ass_render_bytes_are_source(arib, sizeof arib) && !ass_render_bytes_are_source("\0\1", 2));

  n = ass_render_read_folder_sources(dir, cb, NULL, &ign);
  printf("  %d fonte(s), %d ignorado(s), ultima=%s\n", n, ign, last);
  assert(n == 1 && views == 1 && !strcmp(last, "InterDisplay-Regular.ttf"));
  assert(ign == 2);   // the .bin and the .txt; the hidden one and the subfolder are not even looked at
  assert(ass_render_read_folder_sources("/nao/existe", cb, NULL, &ign) == 0 && ign == 0);

  snprintf(c, sizeof c, "rm -rf '%s'", dir);
  if (system(c) != 0) return 1;
  puts("ass_pasta_fontes: tudo ok");
  return 0;
}
