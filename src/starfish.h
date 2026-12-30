// LG'S PLAYER INSIDE OUR OWN PROCESS, FED BY US: StarfishMediaAPIs (libplayerAPIs.so.1).
//
// WHY, WHEN video.c HAS A PLAYER ALREADY: that one (uMS) gets an address and opens the file
// itself, and what it leaves out nobody can add: Dolby Vision in an MKV before webOS 25, the
// second layer of Blu-ray copies, TrueHD. Here the app reads the film and hands over one
// picture after the other, with the Dolby Vision data as it should be. Kodi and Native Jelly
// play this way on the same TVs, without root.
//
// The Dolby Vision test in Settings uses it (dolby_out.c), and films do (film_out.c).
//
// ONE FILM AT A TIME, AND NOT WHILE video.c HAS ONE: the TV has one video decoder for us.
// All calls from one thread, which may wait; the TV's own thread only leaves notes that
// starfish_loaded and the others read. Before webOS 5 the picture needs libAcbAPI as well,
// which this does not do.
#ifndef NV_STARFISH_H
#define NV_STARFISH_H

// 1 = this TV has the library. The first call loads it (some 20 ms).
int   starfish_has(void);

// `payload` as in dolby_out.c. 0 = refused at once. The TV answers later: starfish_loaded.
// THE FIRST CALL INTO LG'S CODE MAY END THE PROCESS without a word: it calls exit(0) when
// webOS does not know the program (measured on webOS 4), so leave a note before.
int   starfish_load(const char *payload);
int   starfish_loaded(void);
int   starfish_play(void);
int   starfish_pause(void);

enum { STARFISH_VIDEO = 1, STARFISH_AUDIO = 2 };
// One whole picture (Annex B) or sound frame, in the order it is decoded, with the time it
// is shown. 1 = taken (and copied), 0 = full, try again later, -1 = refused.
int   starfish_feed(int kind, const void *data, unsigned size, long long ns);

// To another place of the film, paused: what waited inside is thrown away, and the next
// picture fed has to be the keyframe shown at `ms`. 0 = refused, and nothing it is fed after
// that is sure to be taken: close it and load again.
int   starfish_seek(long long ms);
int   starfish_eos(void);                 // nothing follows; starfish_ended once all is shown
int   starfish_ended(void);

// Takes everything back and waits until the TV has let go (3 s at most). After this the
// film player may play again.
void  starfish_close(void);

long long starfish_at(void);              // ns, as the TV last said; -1 = nothing yet
int   starfish_error(void);               // the TV's number for what went wrong, 0 = nothing
void  starfish_hdr(char *dst, int size);  // what it calls the picture: "DolbyVision", "HDR10", "" = not said
int   starfish_dropped(void);             // pictures it says it left out
// Its GStreamer pipeline, whose clock the sound follows when it goes another way
// (truehd_with). NULL = none, or not caught.
void *starfish_pipeline(void);
#endif
