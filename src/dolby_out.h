// THE DOLBY VISION TEST, the TV half: twenty seconds of 4K Dolby Vision through a player of
// our own (starfish.c), with the TrueHD test's bells beside it when there is a soundbar.
//
// WHY IT EXISTS: LG's film player shows Dolby Vision from an MKV as HDR10 on webOS 24, and
// has no TrueHD. A player inside the app could do both, as Kodi's does, but it is a big
// piece of work. This is the smallest thing that tells whether it works on Roro's TV: does
// LG's library run in this program, does the TV switch to Dolby Vision, and do the picture
// and a sound that goes another way keep time?
//
// One thread of its own, from dolby_open to dolby_close; the calls below never wait. The
// sound is truehd_out.c, which whoever calls this opens as well.
#ifndef NV_DOLBY_OUT_H
#define NV_DOLBY_OUT_H
#include <stddef.h>

enum { DVT_OFF = 0, DVT_CHECKING, DVT_READY, DVT_STARTING, DVT_PLAYING, DVT_FAILED };
enum { DVT_NO = 0, DVT_YES = 1, DVT_UNKNOWN = -1 };

typedef struct {
  int parts;       // this TV has the library
  int dolby;       // while it plays: the TV calls the picture Dolby Vision
  int sound;       // while it plays: the soundbar gets TrueHD. UNKNOWN = none was asked for
  int cutShort;    // the app closed in the middle of the test before this one
} DolbyTest;

void dolby_open(const char *clip);                    // tools/dolby/make-clip.py
void dolby_play(const char *window, int withSound);   // `window`: video_lend_window()
void dolby_stop(void);                                // back to DVT_READY
void dolby_close(void);
int  dolby_state(void);
int  dolby_place_due(void);   // 1 once: the picture is there, call video_lend_place (main thread)
void dolby_test(DolbyTest *out);
void dolby_facts(char *dst, size_t size);             // in the TV's own words, for a photo

// What the TV calls the picture, from the player ("DolbyVision", "HDR10") and from its
// picture settings ("dolbyHdrCinema", "hdrCinema"); "" = not said.
int  dolby_is(const char *hdr, const char *mode);
#endif
