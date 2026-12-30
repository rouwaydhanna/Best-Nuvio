// THE RATINGS: read from Trakt with any number from 1 to 10, and given here until Trakt
// has them (trakt_ratings.c). The clock, the network and the disk are pretend.
#include "../src/trakt_ratings.h"
#include "../src/trakt.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static time_t clock_ = 1798600000;             // 2026-12-30
time_t time(time_t *t) { if (t) *t = clock_; return clock_; }

static char sent[2048], *disk;
static int posts, answer = 201, profile = 1, on = 1, bad, whole = 1, partway;
static const char *token = "a", *reply = "{}", *films = "[]", *shows = "[]";
char *net_post_st(const char *u, int s, const char *const *c, const char *b, int *st) {
  size_t n = strlen(sent);
  (void)s; (void)c;
  snprintf(sent + n, sizeof sent - n, "%s %s\n", strstr(u, "/sync/") + 6, b);
  posts++; *st = answer;
  return answer ? strdup(reply) : NULL;
}
char *trakt_download_pages(const char *u, int l, const char *const *c) {
  (void)l; (void)c;
  if (partway) { partway = 0; trakt_rate("tt50", "movie", 7); trakt_ratings_wait(3000); }
  return bad ? NULL : strdup(strstr(u, "/shows") ? shows : films);
}
int trakt_pages_whole(void) { return whole; }
int trakt_active(void) { return on; }
int trakt_refused(void) { return answer == 401; }
int trakt_headers(const char **c, char *a, size_t n, char *k, size_t nk) {
  if (!on) return 0;
  snprintf(a, n, "Bearer %s", token); snprintf(k, nk, "k"); c[0] = a; c[1] = "v"; c[2] = k; c[3] = NULL;
  return 1;
}
int profiles_active(void) { return profile; }
char *data_read(const char *n) { (void)n; return disk ? strdup(disk) : NULL; }
int data_write(const char *n, const char *c) { (void)n; free(disk); disk = strdup(c); return 1; }
int data_erase(const char *n) { (void)n; free(disk); disk = NULL; return 1; }

static int fetch(void) {
  const char *c[4]; char a[220], k[140];
  trakt_headers(c, a, sizeof a, k, sizeof k);
  return trakt_ratings_read(c);
}
static void later(int s) {       // so many seconds on, and one more frame
  clock_ += s; sent[0] = 0; posts = 0;
  trakt_ratings_pump(clock_);
  usleep(30000);                 // the thread that sends
}

int main(void) {
  char left[400];
  // Left by the last run: one Trakt has as it is, one it has from somebody later, one it
  // doesn't have, one too old, one of another profile, one of nothing.
  snprintf(left, sizeof left, "1\tmovie\ttt1\t8\t%ld\n1\tmovie\ttt2\t3\t%ld\n1\tseries\ttt3\t10\t%ld\n1\tmovie\ttt4\t10\t%ld\n2\tmovie\ttt5\t7\t%ld\nbroken\n",
           (long)clock_ - 60, (long)clock_ - 86400, (long)clock_ - 60, (long)clock_ - 40 * 86400, (long)clock_ - 60);
  disk = strdup(left);
  films = "[{\"rated_at\":\"2026-01-01T10:00:00.000Z\",\"rating\":8,\"type\":\"movie\",\"movie\":{\"title\":\"One\",\"ids\":{\"trakt\":1,\"imdb\":\"tt1\",\"tmdb\":11}}},"
          "{\"type\":\"movie\",\"movie\":{\"title\":\"Two \\\"ids\\\"\",\"ids\":{\"trakt\":2,\"imdb\":\"tt2\",\"tmdb\":12}},\"rating\":10,\"rated_at\":\"2026-12-30T20:00:00.000Z\"},"
          "{\"rated_at\":\"2026-01-01T10:00:00.000Z\",\"rating\":1,\"type\":\"movie\",\"movie\":{\"title\":\"No IMDb\",\"ids\":{\"trakt\":3,\"imdb\":null,\"tmdb\":13}}}]";
  shows = "[{\"rated_at\":\"2026-01-01T10:00:00.000Z\",\"rating\":9,\"type\":\"show\",\"show\":{\"title\":\"S\",\"ids\":{\"trakt\":9,\"imdb\":\"tt9\",\"tmdb\":11}}}]";
  later(0);
  assert(!posts && trakt_rating("tt9", "series") == -1 && trakt_rating("tt3", "series") == 10);
  bad = 1; assert(!fetch() && trakt_rating("tt9", "series") == -1); bad = 0;
  whole = 0; assert(!fetch() && !trakt_ratings_known()); whole = 1;
  assert(fetch() && trakt_ratings_known());
  assert(trakt_rating("tt1", "movie") == 8 && trakt_rating("tmdb:11", "movie") == 8 && trakt_rating("tmdb:13", "movie") == 1);
  assert(trakt_rating("tt9:2:5", "series") == 9 && trakt_rating("tmdb:11", "series") == 9 && trakt_rating("tt77", "movie") == 0);
  puts("ok any number, by both ids, films and shows apart, an episode is its show");

  later(0);
  assert(posts == 1 && strstr(sent, "{\"shows\":[{\"rating\":10,\"ids\":{\"imdb\":\"tt3\"}}]}"));
  assert(trakt_rating("tt2", "movie") == 10 && disk && strstr(disk, "tt5") && !strstr(disk, "tt3") && !strstr(disk, "tt4"));
  profile = 2; later(0); assert(posts == 1 && strstr(sent, "tt5") && !disk); profile = 1;
  puts("ok what the last run left goes once the list is known, unless Trakt has something newer");

  // Pressing past the choices and back to where it was: Trakt hears nothing.
  trakt_rate("tt1", "movie", 10); later(1); assert(!posts && trakt_rating("tmdb:11", "movie") == 10);
  trakt_rate("tt1", "movie", 7); later(1); assert(!posts);
  trakt_rate("tmdb:11", "movie", 8); later(3); assert(!posts && !disk && trakt_rating("tt1", "movie") == 8);
  trakt_rate("tt1", "movie", 10); trakt_rate("tt1", "movie", 7); later(3);
  assert(posts == 1 && strstr(sent, "ratings {\"movies\":[{\"rating\":7") && !disk && trakt_rating("tmdb:11", "movie") == 7);
  answer = 200; trakt_rate("tmdb:13", "movie", 0); later(3);
  assert(posts == 1 && strstr(sent, "ratings/remove {\"movies\":[{\"ids\":{\"tmdb\":13}}]}") && trakt_rating("tmdb:13", "movie") == 0);
  answer = 201;
  puts("ok only the last press goes out, and none when it ends where it began");

  answer = 0; trakt_rate("tt20", "movie", 10); later(3);
  assert(posts == 1 && disk && trakt_rating("tt20", "movie") == 10 && trakt_rating_state("tt20", "movie") == TRAKT_RATING_WAITS);
  later(1); assert(!posts);
  answer = 503; later(20); assert(posts == 1 && disk);
  later(20); assert(!posts);
  answer = 201; later(60); assert(posts == 1 && !disk && trakt_rating_state("tt20", "movie") == TRAKT_RATING_FINE);
  later(9000); assert(!posts);
  puts("ok no network or Trakt down: it goes again, later each time, until Trakt has it");

  answer = 401; trakt_rate("tt21", "movie", 3); trakt_ratings_wait(0); later(3); assert(!posts && disk);   // refused: held
  answer = 201; token = "b"; later(0); assert(posts == 1 && strstr(sent, "tt21") && trakt_rating("tt1", "movie") == -1);
  assert(fetch() && trakt_rating("tt1", "movie") == 8);
  puts("ok an expired token: it goes with the new one, and the list is read again");

  reply = "{\"added\":{\"movies\":0},\"not_found\":{\"movies\":[{\"ids\":{\"imdb\":\"tt22\"}}],\"shows\":[]}}";
  trakt_rate("tt22", "movie", 10); later(3);
  assert(posts == 1 && !disk && trakt_rating("tt22", "movie") == 0 && trakt_rating_state("tt22", "movie") == TRAKT_RATING_REFUSED);
  later(9000); assert(!posts);
  reply = "{\"added\":{\"movies\":1},\"not_found\":{\"movies\":[],\"shows\":[]}}";
  trakt_rate("tt22", "movie", 7); assert(trakt_rating_state("tt22", "movie") == TRAKT_RATING_FINE);
  later(3); assert(posts == 1 && trakt_rating("tt22", "movie") == 7);
  puts("ok a title Trakt doesn't know is said so, and not asked again");

  partway = 1; assert(!fetch() && trakt_rating("tt50", "movie") == 7);       // the list is older than the press
  sent[0] = 0; posts = 0; trakt_rate("tt51", "series", 10); trakt_ratings_wait(3000); assert(posts == 1 && !disk);
  puts("ok a list from before the press doesn't undo it, and closing sends what was just pressed");

  on = 0; later(0); assert(!trakt_rate("tt1", "movie", 10) && trakt_rating("tt1", "movie") == -1);
  assert(!trakt_rate("kitsu:1", "movie", 10));
  puts("ok no account, nothing kept of the last one");
  free(disk);
  return 0;
}
