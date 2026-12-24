// The clock while a seek is on its way (src/media_clock.c). The reports are what the TV
// sends: the old place for a while, then the new one.
#include "media_clock.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>

static double now = 1000.0;
static int near_(double a, double b) { return fabs(a - b) < 0.001; }
// One report, a quarter of a second after the last. What the bar shows then.
static double says(double pos) { now += 0.25; media_clock_report(pos, now, 1); return media_clock_read(now); }
static void playingAt(double pos) { media_clock_sample(0, now, 0); says(pos); assert(near_(media_clock_read(now), pos)); }
static void seekTo(double pos) { media_clock_seek(pos, now); assert(near_(media_clock_read(now), pos)); }

static void forwardAndBack(void) {
  // Ten seconds forward: the TV says 100 four more times before it is at 110.
  playingAt(100);
  seekTo(110);
  assert(near_(says(100), 110) && media_clock_seeking());      // the command still waits
  media_clock_seek_sent();
  for (int i = 0; i < 4; i++) assert(near_(says(100 + i * 0.25), 110));
  assert(near_(media_clock_read(now + 5), 110));               // and it does not run ahead by itself
  assert(near_(says(110), 110) && !media_clock_seeking());
  assert(near_(media_clock_read(now + 0.1), 110.1));           // the film runs again
  // Twenty back, landing on a key frame a little before.
  seekTo(90); media_clock_seek_sent();
  assert(near_(says(110.3), 90) && near_(says(110.5), 90));
  assert(near_(says(88.5), 88.5) && !media_clock_seeking());
  puts("ok the bar stays on the chosen place until the film is there");
}

static void playAndPause(void) {
  // "playing", "paused" and the end of buffering arrive in between.
  playingAt(100);
  seekTo(120); media_clock_seek_sent();
  media_clock_running(now, 1); assert(near_(media_clock_read(now + 0.2), 120));
  media_clock_running(now + 0.2, 0); media_clock_running(now + 0.4, 1);
  assert(near_(media_clock_read(now + 1), 120));
  assert(near_(says(100), 120) && near_(says(120.5), 120.5));
  puts("ok play, pause and buffering do not move a waiting clock");
}

static void oneAfterAnother(void) {
  // A second seek before the first landed: the film passes through the first place.
  playingAt(100);
  seekTo(160); media_clock_seek_sent();
  assert(near_(says(100), 160));
  seekTo(170);
  assert(near_(says(160), 170));                               // landed on the first, second not sent yet
  media_clock_seek_sent();
  media_clock_seek_done(now);                                  // that is the first one's
  assert(near_(says(160.25), 170) && near_(says(160.5), 170) && near_(says(160.75), 170));
  assert(near_(says(170), 170) && !media_clock_seeking());
  puts("ok two seeks in a row: no stop at the first one's place");
}

static void farKeyFrame(void) {
  // Lands nearer to where it began than to the target. "seekDone" says it is there.
  playingAt(100);
  seekTo(110); media_clock_seek_sent();
  assert(near_(says(100), 110));
  media_clock_seek_done(now);
  assert(near_(says(100), 110));                               // one last old report
  assert(near_(says(103), 103) && !media_clock_seeking());
  // Without it, three seconds of film running there say the same.
  playingAt(100);
  seekTo(110); media_clock_seek_sent();
  double at = 103; int n = 0;
  while (media_clock_seeking() && n < 100) { says(at); at += 0.25; n++; }
  assert(n >= 10 && n <= 14);
  puts("ok a far key frame, with and without seekDone");
}

static void refused(void) {
  // The source does not seek and plays on: after a moment the bar tells the truth.
  playingAt(100);
  seekTo(900); media_clock_seek_sent();
  double at = 100; int n = 0;
  while (media_clock_seeking() && n < 100) { at += 0.25; says(at); n++; }
  assert(n < 14 && near_(media_clock_read(now), at));
  // A film that waits for data is not a refusal, however long it takes.
  playingAt(100);
  seekTo(900); media_clock_seek_sent();
  for (int i = 0; i < 200; i++) assert(near_(says(100), 900));
  assert(near_(says(900), 900));
  puts("ok a refused seek is given up, a slow one is not");
}

static void oddReports(void) {
  playingAt(100);
  seekTo(90); media_clock_seek_sent();
  assert(near_(says(0), 90) && near_(says(89), 89));           // 0 in the middle of a jump
  playingAt(100);
  seekTo(0); media_clock_seek_sent();                          // from the beginning
  assert(near_(says(100), 0) && near_(says(0), 0) && !media_clock_seeking());
  playingAt(100);
  seekTo(100.4); media_clock_seek_sent();                      // to where it already is
  assert(near_(says(100.2), 100.2) && !media_clock_seeking());
  playingAt(100);
  seekTo(500);                                                 // another film opens meanwhile
  media_clock_sample(0, now, 0);
  assert(!media_clock_seeking() && near_(says(0.5), 0.5));
  puts("ok zero, start over, the same place, another film");
}

int main(void) {
  forwardAndBack(); playAndPause(); oneAfterAnother(); farKeyFrame(); refused(); oddReports();
  puts("ALL MEDIA CLOCK TESTS PASSED");
  return 0;
}
