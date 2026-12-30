// DOLBY TRUEHD TO THE SOUNDBAR, UNCHANGED: the TV half of the sound test in Settings.
//
// WHY IT EXISTS: films go to LG's own player (video.c), and that one has no TrueHD, the
// sound on big Blu-ray copies (and the Atmos inside it). In 2026 Kodi and Native Jelly
// found another way that needs no root: the app itself hands the packed TrueHD to LG's
// GStreamer `audiosink`, which passes it on over eARC as it is. Nobody has reported it on
// a C4, only that its software has every part. This is the smallest thing that can tell:
// a short clip, no picture, nothing of the player touched.
//
// Everything runs on one thread of its own, which lives from truehd_open to truehd_close.
// The calls below never wait for the TV.
#ifndef NV_TRUEHD_OUT_H
#define NV_TRUEHD_OUT_H

#include <stddef.h>

enum {
  THD_OFF = 0,
  THD_CHECKING,    // asking the TV what it has and where its sound goes
  THD_READY,       // truehd_tv() says what it found
  THD_STARTING,    // the clip is on its way, the soundbar not yet switched
  THD_WAITING,     // switched; the picture it belongs to (truehd_with) does not play yet
  THD_PLAYING,     // the TV passes it on; whether the soundbar plays it, only an ear can tell
  THD_MIXED,       // it kept mixing the sound itself: nothing was heard
  THD_FAILED       // the clip could not be played at all
};
enum { THD_NO = 0, THD_YES = 1, THD_UNKNOWN = -1 };

typedef struct {
  int parts;         // this TV's software has what the way needs
  int soundbar;      // the sound goes out over HDMI (ARC or eARC)
  int earc;          // that link is eARC, the only one wide enough
  int takes;         // the soundbar says it takes TrueHD
  int passThrough;   // Digital Sound Output is on Pass Through
  int sends;         // while it plays: the TV itself calls what it sends TrueHD
} TruehdTv;

#define THD_CLIP_S 20.48f   // the clip's length; it starts over without a seam
#define THD_LEAD_NS 300000000ull   // the clip begins this long after the pipeline's start

void  truehd_open(const char *clip);   // the packed clip, tools/truehd/make-clip.py
void  truehd_play(void);
void  truehd_stop(void);               // back to THD_READY
// The next truehd_play keeps time with this GStreamer pipeline, which may still be paused;
// NULL = on its own. It has to live until truehd_quiet() after a stop.
void  truehd_with(void *pipeline);
int   truehd_quiet(void);              // 1 = nothing of the last run is left
void  truehd_close(void);
int   truehd_state(void);
void  truehd_tv(TruehdTv *out);
float truehd_at(void);                 // second of the clip that is due, -1 = none
void  truehd_facts(char *dst, size_t size);   // the TV's own words, for a photo of the card

// THE SOUND OF A FILM, the same way out (film_out.c), beside a picture that LG's in-process
// player shows (starfish.h). The film's thread makes all six calls; the card is closed then.
int   truehd_film_ready(void);         // asks the TV, up to a second or so. 1 = it can go out; then truehd_film_close is due
void  truehd_film_open(void *picture, int atmos);   // that player's pipeline
// One burst (film_mat.h), heard when the picture fed with the same `ns` is seen. 1 = taken,
// 0 = not now, -1 = this way is closed (truehd_film_step says why).
int   truehd_film_feed(const unsigned char *burst, long long ns);
void  truehd_film_jump(void);          // right BEFORE the picture jumps: all that waits is void
int   truehd_film_step(void);          // every 10 to 20 ms: keeps the two together. THD_STARTING to THD_FAILED
void  truehd_film_close(void);

// What the TV's two services answer, read apart for tests/truehd_out.sh.
void  truehd_read_output(const char *json, TruehdTv *tv);   // audio/getSoundOutput
void  truehd_read_arc(const char *json, TruehdTv *tv);      // arccontroller/getARCState
void  truehd_read_digital(const char *json, TruehdTv *tv);  // settingsservice/getSystemSettings
#endif
