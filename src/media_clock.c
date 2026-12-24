#include "media_clock.h"
#include <pthread.h>
#include <math.h>
static pthread_mutex_t mu=PTHREAD_MUTEX_INITIALIZER;
static double position,sampledAt;
static int moving;
static double rate=1.0;

// The seek on its way: see media_clock.h.
#define SEEK_LEFT_N     4      // places it can still report from: one per seek not yet landed
#define SEEK_RAN_SEC    3.0    // the film ran this long somewhere else: that is where it is
#define SEEK_STEP_SEC   1.5    // more than this between two reports is a jump, not playing
#define SEEK_NEAR_SEC   15.0   // a key frame is never further from the target than this
#define SEEK_SETTLE_SEC 0.5    // after "seekDone", the time a last old report may take
static int    seeking,sent,owed;
static double target,lastReport,ran;
static double left[SEEK_LEFT_N];
static int    nLeft;
static double doneAt=-1.0,doneReport;

static double readAt(double now){double dt=now-sampledAt;if(seeking)return target;if(dt<0)dt=0;if(dt>.25)dt=.25;return position+(moving?dt*rate:0);}
static void setAt(double value,double now,int running){position=value;sampledAt=now;moving=running;}
static void endSeek(void){seeking=sent=owed=nLeft=0;ran=0;doneAt=-1.0;}
void media_clock_sample(double value,double now,int running){if(!isfinite(value)||value<0||!isfinite(now))return;pthread_mutex_lock(&mu);endSeek();lastReport=value;setAt(value,now,running);pthread_mutex_unlock(&mu);}
void media_clock_running(double now,int running){pthread_mutex_lock(&mu);setAt(readAt(now),now,running);pthread_mutex_unlock(&mu);}
double media_clock_read(double now){pthread_mutex_lock(&mu);double value=readAt(now);pthread_mutex_unlock(&mu);return value;}

void media_clock_rate(double now,double r){if(!isfinite(r)||r<=0)r=1.0;pthread_mutex_lock(&mu);setAt(readAt(now),now,moving);rate=r;pthread_mutex_unlock(&mu);}

static void leaves(double place) {
  if (nLeft == SEEK_LEFT_N) {
    for (int i = 1; i < nLeft; i++) left[i - 1] = left[i];
    nLeft--;
  }
  left[nLeft++] = place;
}

void media_clock_seek(double to, double now) {
  if (!isfinite(to) || !isfinite(now)) return;
  if (to < 0) to = 0;
  pthread_mutex_lock(&mu);
  // A second seek before the first landed: the film may still pass through the
  // first one's place. One that was never sent leaves no trace.
  if (!seeking) { nLeft = 0; leaves(lastReport); }
  else if (sent) leaves(target);
  target = to;
  setAt(to, now, 0);
  seeking = 1; sent = 0; ran = 0; doneAt = -1.0;
  pthread_mutex_unlock(&mu);
}

void media_clock_seek_sent(void) {
  pthread_mutex_lock(&mu);
  if (seeking) { sent = 1; owed++; ran = 0; doneAt = -1.0; }
  pthread_mutex_unlock(&mu);
}

void media_clock_seek_done(double now) {
  pthread_mutex_lock(&mu);
  if (owed > 0) owed--;
  if (seeking && sent && !owed) { doneAt = now; doneReport = lastReport; }
  pthread_mutex_unlock(&mu);
}

// Does this report come from the place the seek chose?
static int landed(double value, double now) {
  double step = value - lastReport, there = fabs(value - target);
  if (!sent) return 0;
  // Emptied in the middle of a jump, a pipeline can answer 0. That is no place.
  if (value <= 0 && target > 1.0) return 0;
  // The pipeline said it arrived: wherever it is now is the place.
  if (doneAt >= 0 && (fabs(value - doneReport) > 0.3 || now - doneAt > SEEK_SETTLE_SEC)) return 1;
  // A seek to where the film already was has nowhere to snap back to.
  if (nLeft == 1 && fabs(left[0] - target) < 1.0) return 1;
  // Playing on for seconds somewhere else: the seek was refused, or landed far off.
  if (step > 0 && step < SEEK_STEP_SEC) ran += step;
  if (ran >= SEEK_RAN_SEC) return 1;
  if (there > SEEK_NEAR_SEC) return 0;
  for (int i = 0; i < nLeft; i++)
    if (fabs(value - left[i]) <= there) return 0;
  return 1;
}

int media_clock_report(double value, double now, int running) {
  int mine;
  if (!isfinite(value) || value < 0 || !isfinite(now)) return 0;
  pthread_mutex_lock(&mu);
  mine = !seeking || landed(value, now);
  lastReport = value;
  if (mine) { if (seeking) endSeek(); setAt(value, now, running); }
  pthread_mutex_unlock(&mu);
  return mine;
}

int media_clock_seeking(void) {
  pthread_mutex_lock(&mu);
  int s = seeking;
  pthread_mutex_unlock(&mu);
  return s;
}
