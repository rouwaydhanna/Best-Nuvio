// The rules of "Where were we?" (recap_rules.c). No network, no screen.
#include "recap_rules.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

#define DAY 86400000LL
static const RecapEp LIST[] = { { 2, 1 }, { 1, 1 }, { 1, 2 }, { 1, 3 }, { 0, 1 }, { 2, 2 }, { 1, 4 } };
#define N ((int)(sizeof LIST / sizeof LIST[0]))
static const RecapEp NOBODY = { 0, 0 };

// "1x3", "1x3 stopped" or "none".
static const char *pick(RecapEp target, RecapEp last, double resume, double dur) {
  static char s[32];
  RecapEp e = { 0, 0 };
  int what = recap_pick(LIST, N, target, last, resume, dur, &e);
  if (what == RECAP_NONE) return "none";
  snprintf(s, sizeof s, "%dx%d%s", e.season, e.episode, what == RECAP_STOPPED ? " stopped" : "");
  return s;
}
#define SAYS(what, ...) do { const char *is = pick(__VA_ARGS__); \
  if (strcmp(is, what)) { printf("line %d: %s, not %s\n", __LINE__, is, what); return 1; } } while (0)

static const char *ago(long long days) {
  static const char *U[] = { "days", "weeks", "months", "year", "years" };
  static char s[32];
  int many, u = recap_ago(1000 * DAY - days * DAY, 1000 * DAY, &many);
  snprintf(s, sizeof s, "%d %s", many, U[u]);
  return s;
}

int main(void) {
  long long now = 20000 * DAY;
  // When it comes.
  assert(!recap_due(now - 60 * DAY, now, RECAP_OFF));
  assert(!recap_due(0, now, RECAP_TWO_WEEKS));                 // never watched
  assert(!recap_due(now - 13 * DAY, now, RECAP_TWO_WEEKS) && recap_due(now - 14 * DAY, now, RECAP_TWO_WEEKS));
  assert(recap_due(now - 7 * DAY, now, RECAP_WEEK) && !recap_due(now - 29 * DAY, now, RECAP_MONTH));
  assert(!recap_due(now + DAY, now, RECAP_WEEK) && !recap_due(now - 60 * DAY, now, 9));
  puts("ok  only after the days somebody chose");

  // Which episode it is about.
  SAYS("1x2", (RecapEp){ 1, 3 }, (RecapEp){ 1, 2 }, 0, 0);
  SAYS("1x2", (RecapEp){ 1, 3 }, NOBODY, 0, 0);                // only Trakt knows of it
  SAYS("1x4", (RecapEp){ 2, 1 }, NOBODY, 0, 0);                // over the end of a season
  SAYS("1x1", (RecapEp){ 1, 4 }, (RecapEp){ 1, 1 }, 0, 0);     // two were skipped
  SAYS("1x2", (RecapEp){ 1, 3 }, (RecapEp){ 7, 7 }, 0, 0);     // numbered another way elsewhere
  SAYS("none", (RecapEp){ 1, 1 }, NOBODY, 0, 0);               // the first one
  SAYS("none", (RecapEp){ 0, 1 }, (RecapEp){ 1, 2 }, 0, 0);    // a special
  puts("ok  the last one watched, or the one before this");

  // Stopped somewhere in it.
  SAYS("1x3 stopped", (RecapEp){ 1, 3 }, (RecapEp){ 1, 3 }, 900, 2880);
  SAYS("1x3 stopped", (RecapEp){ 1, 3 }, (RecapEp){ 1, 3 }, 400, 1400);   // a third of a short one
  SAYS("1x3 stopped", (RecapEp){ 1, 3 }, NOBODY, 900, 0);
  SAYS("1x2", (RecapEp){ 1, 3 }, (RecapEp){ 1, 3 }, 200, 2880);           // a few minutes say little
  SAYS("1x2", (RecapEp){ 1, 3 }, (RecapEp){ 1, 3 }, -1, 2880);            // from the beginning
  puts("ok  one that was left halfway tells about itself");

  // Going back on purpose.
  SAYS("none", (RecapEp){ 1, 2 }, (RecapEp){ 2, 1 }, 0, 0);
  SAYS("none", (RecapEp){ 1, 3 }, (RecapEp){ 1, 3 }, 0, 2880);
  SAYS("none", (RecapEp){ 1, 3 }, (RecapEp){ 1, 3 }, 2800, 2880);
  puts("ok  nothing for somebody who watches it again");

  assert(!strcmp(ago(7), "7 days") && !strcmp(ago(13), "13 days") && !strcmp(ago(14), "2 weeks"));
  assert(!strcmp(ago(23), "3 weeks") && !strcmp(ago(59), "8 weeks") && !strcmp(ago(60), "2 months"));
  assert(!strcmp(ago(364), "12 months") && !strcmp(ago(400), "1 year") && !strcmp(ago(800), "2 years"));
  puts("ok  how long ago");

  { char s[420]; memset(s, 'a', sizeof s - 1); s[sizeof s - 1] = 0;
    assert(recap_read_ms("") == 9000 && recap_read_ms(NULL) == 9000 && recap_read_ms(s) > 20000 && recap_read_ms(s) <= 24000);
    assert(recap_read_ms("\xc3\xa9") == recap_read_ms("e")); }
  puts("ok  time to read");

  { char f[5][64];
    const char *j = "{\"id\":1,\"stills\":[{\"file_path\":\"/a.jpg\",\"width\":1920},{\"file_path\":\"/b.jpg\"},"
                    "{\"file_path\":null},{\"file_path\":\"/c.jpg\"}]}";
    assert(recap_stills(j, "https://image.tmdb.org/t/p/w780/a.jpg", f, 5) == 2 && !strcmp(f[0], "/b.jpg") && !strcmp(f[1], "/c.jpg"));
    assert(recap_stills(j, "", f, 2) == 2 && !strcmp(f[0], "/a.jpg"));
    assert(recap_stills("{\"stills\":[{\"file_path\":\"/a.jpg\"}]}", "", f, 5) == 0);
    assert(recap_stills("{\"stills\":[]}", "", f, 5) == 0 && recap_stills(NULL, "", f, 5) == 0); }
  puts("ok  TMDB's stills, without the one the card shows");
  return 0;
}
