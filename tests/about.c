// The length at the end of a catalog's line, which the Library filters by.
//   bash tests/about.sh
#include "../src/about.h"
#include <stdio.h>
#include <string.h>

// Neither the network nor the disk is exercised here.
char *net_download(const char *url, int seconds) { (void)url; (void)seconds; return NULL; }
char *data_read(const char *name_str) { (void)name_str; return NULL; }
int   data_write_light(const char *name_str, const char *content) { (void)name_str; (void)content; return 1; }
const char *i18n(const char *s) { return s; }
const char *desc_genre_pt(const char *g) { return g; }

static int failures;
static void is(const char *meta, int minutes) {
  int m = about_minutes(meta);
  printf("  %-40s %4d %s\n", meta, m, m == minutes ? "ok" : "FAILED");
  if (m != minutes) failures++;
}

int main(void) {
  TitleAbout a;
  CatItem c;
  is("2024  \xc2\xb7  1h 52min", 112);
  is("2024 \xc2\xb7 48 min", 48);
  is("112 min", 112);
  is("2024 \xc2\xb7 2h", 120);
  is("2024", 0);
  is("2024 \xc2\xb7 3 seasons", 0);
  is("", 0);
  // What Trakt's answer says of a title reaches whoever asks for it, by its episode too.
  { static const char SHOW[] = "{\"title\":\"X\",\"year\":2021,\"overview\":\"What it is.\",\"runtime\":50,\"genres\":[\"drama\",\"science-fiction\"]}";
    about_trakt("tt1", 1, SHOW, SHOW + sizeof SHOW - 1); }
  if (!about_get("tt1:2:3", &a) || a.minutes != 50 || a.year != 2021 || strcmp(a.synopsis, "What it is.")) { puts("  Trakt's answer FAILED"); failures++; }
  memset(&c, 0, sizeof c);
  snprintf(c.imdb, sizeof c.imdb, "tt1"); snprintf(c.kind, sizeof c.kind, "series");
  if (!about_fill(&c) || about_minutes(c.meta) != 50 || !strstr(c.genre_name, "Drama") || !c.synopsis[0]) {
    printf("  about_fill FAILED: '%s' '%s'\n", c.genre_name, c.meta); failures++; }
  if (about_get("tt2", &a)) { puts("  an unknown title FAILED"); failures++; }
  printf(failures ? "%d FAILED\n" : "about: all ok\n", failures);
  return failures != 0;
}
