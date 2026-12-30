// A FILM PLAYER OF OUR OWN: Dolby Vision and TrueHD out of an MKV.
//
// WHY: LG's film player (video.c) shows Dolby Vision in an MKV as HDR10 before webOS 25, and
// leaves TrueHD out. This one reads the file itself (film_src.c, film_mkv.c), makes one
// Dolby Vision layer of two (film_nal.c, film_rpu.c) and hands picture after picture to LG's
// in-process player (starfish.c), with TrueHD beside it on the same clock (film_mat.c,
// truehd_out.c). Other sound goes through LG's in-process player as well.
//
// IT STANDS IN FOR LG'S FILM PLAYER: what happens is told in that one's own words
// ({"currentTime":1234}), so video.c listens to both alike and the rest of the app does not
// know which one plays. What it can't take, or fails at, goes back to LG's (film_state).
//
// One thread of its own per film. The calls below never wait.
#ifndef NV_FILM_OUT_H
#define NV_FILM_OUT_H

#include "film_mkv.h"

enum {
  FILM_OFF = 0,
  FILM_OPENING,     // reading what the film is
  FILM_READY,       // told; waits for film_go, so that the first place and sound are the wanted ones
  FILM_ON,
  FILM_NOT_OURS,    // nothing in it that LG's player would not do as well; nothing was told
  FILM_BROKEN,      // it did not work: LG's player should go on at film_at()
  FILM_LOST         // the TV took it away (another app): the same again once that is over
};

typedef struct {
  const char *url;
  const char *const *headers;   // as in net_download_with, may be NULL
  const char *window;           // the exported window's name
  void (*tell)(const char *json, unsigned who);   // on the film's thread
  unsigned who;
} FilmOrder;

void film_prepare(void);                 // main thread, early: opens LG's library, on a thread of its own
int  film_can(void);                     // this TV has the parts, and they are ready
int  film_truehd(void);                  // the soundbar takes TrueHD. 1 until a film found out that it doesn't
void film_start(const FilmOrder *o);     // copies what it needs; the film before it is stopped
void film_stop(void);
int  film_gone(void);                    // 1 = the TV's decoder is free again
int  film_state(void);
void film_go(void);
void film_play(void);
void film_pause(void);
void film_seek(double seconds);
void film_audio(int i);                  // of the list it told
void film_hand_over(void);               // LG's player should go on (another speed): FILM_BROKEN follows
double film_at(void);                    // seconds: where it is, or is going to
int  film_audio_now(void);               // it may have had to take another one itself

// Track `i` of the list it told, for what LG's words have no place for; NULL = no such
// track. Only from inside `tell`.
const FilmTrack *film_audio_track(int i);
int  film_audio_lg(int i);               // which number LG's player gives it, -1 = it leaves it out
int  film_audio_ours(int i);             // 0 = one only LG's player has: film_audio ends in FILM_BROKEN

void film_why(char *dst, size_t size);   // why the last film left for LG's player, in a few words
int  film_place_due(void);               // 1 once: a picture is there, place the window (main thread)

// The app closed while a film was starting the last time: LG's library can end the whole
// program without a word. Then this stays off until film_again().
int  film_cut_short(void);
void film_again(void);

#endif
