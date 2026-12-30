// An MKV film taken apart while it downloads, for a player of our own (film_out.h): what is
// in it, where its keyframes are, and then one picture or piece of sound after the other.
//
// src/mkv.c reads the names of the tracks and nothing else; this follows the file through.
// It never waits: when the next piece has not come yet it says so.
#ifndef NV_FILM_MKV_H
#define NV_FILM_MKV_H

#include "film_src.h"

enum { FT_VIDEO = 1, FT_AUDIO = 2, FT_SUBTITLE = 17 };       // Matroska's own numbers

typedef struct {
  int      number;               // what the blocks call it
  int      kind;                 // FT_
  char     codec[40];            // CodecID, "V_MPEGH/ISO/HEVC"
  uint8_t *priv; int nPriv;      // CodecPrivate
  char     lang[12], name[96];
  int      isDefault, forced, original, commentary;
  int64_t  everyNs;              // a frame's length, 0 = not said
  int64_t  delayNs;              // its times are this much late (what the encoder put in front)
  int      width, height;
  int      channels, rate, bits; // rate in Hz
  // Dolby Vision as the container tells it; profile 0 = it says nothing.
  int      dvProfile, dvLevel, dvBase, dvSecond, dvCompat;
  int      transfer;             // how light is coded: 16 PQ, 18 HLG, 0 = not said
  uint8_t  strip[16]; int nStrip;   // bytes every frame starts with, left out of the file
  int      packed;               // compressed or locked in a way this can't undo
} FilmTrack;

typedef struct { int64_t ns, pos; } FilmCue;                 // a keyframe, and its cluster

#define FILM_TRACKS 128
typedef struct {
  FilmSrc  *src;
  FilmTrack t[FILM_TRACKS]; int n;
  FilmCue  *cue; int nCues;
  int64_t   durNs, scale;
  int64_t   body;                // what positions in the file count from
  int64_t   first, cues, info, tracks;    // where those elements are, 0 = not found
  // Going through it.
  int64_t   at, clusterMs;       // `clusterMs` in units of `scale`
  uint64_t  want;                // bit i: t[i] is wanted
  uint8_t  *buf; size_t nBuf, room;
  struct { int64_t ns; size_t from, len; } lace[256]; int laces, laced, laceTrack, laceKey;
} FilmMkv;

typedef struct {
  int            track;          // index into t[]
  int64_t        ns;             // when it is shown or heard, from the start of the film
  int            key;
  const uint8_t *data; size_t n; // good until the next call
} FilmPiece;

// Reads what the film is. Blocks, on the thread it is called from; `stop` (may be NULL) is
// asked often. 1 = ready to go on with fm_seek; 0 = not an MKV, no cues, or the source
// failed, with the reason in `why`.
int  fm_open(FilmMkv *m, FilmSrc *src, int (*stop)(void *), void *u, char *why, size_t room);
void fm_close(FilmMkv *m);       // not the source

void fm_want(FilmMkv *m, uint64_t tracks);
int64_t fm_seek(FilmMkv *m, int64_t ns);   // goes to the last keyframe at or before `ns`, returns its time

// 1 = a piece; 0 = not here yet; -1 = the end of the film; -2 = the source has failed.
int  fm_next(FilmMkv *m, FilmPiece *p);

#endif
