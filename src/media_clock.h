#ifndef NV_MEDIA_CLOCK_H
#define NV_MEDIA_CLOCK_H
/* Backend clock: timestamped media samples, bounded extrapolation, no
 * smoothing or accumulated correction across a seek. */
void media_clock_sample(double position,double now,int running);
void media_clock_running(double now,int running);
double media_clock_read(double now);
/* Playback rate used to extrapolate between samples (1.0 = normal). */
void media_clock_rate(double now,double rate);

/* A SEEK ON ITS WAY. The TV takes a second or more to jump, and until then it
 * goes on reporting the place the film left. Those reports used to move the bar
 * back to where the seek began, and forward again when the film arrived (Roro,
 * 2026-12-24: "it snaps back to where it started from"). So from media_clock_seek
 * on, the clock stands on the chosen place until a report comes from there.
 *
 * media_clock_seek       the place was chosen (the command may still be waiting)
 * media_clock_seek_sent  the command went out: from now on reports can be the new place
 * media_clock_seek_done  the pipeline says a seek ended ("seekDone"). A hint: what
 *                        it is for is a film that lands on a key frame far from the
 *                        target. Without it the clock still finds its way.
 * media_clock_report     a position the pipeline reported. 1 = it is the clock now,
 *                        0 = it is from before the seek, and was left out
 * media_clock_seeking    1 while the clock waits for the film to arrive
 * media_clock_sample (above) sets the clock outright, and ends any seek. */
void media_clock_seek(double target,double now);
void media_clock_seek_sent(void);
void media_clock_seek_done(double now);
int  media_clock_report(double position,double now,int running);
int  media_clock_seeking(void);
#endif
