// What the sound of a film is, for a player of our own (film_out.h): which way it can go
// out, how LG's player wants to be told about it, and whether there is Atmos inside, which
// no MKV says and only the sound itself knows.
#ifndef NV_FILM_SOUND_H
#define NV_FILM_SOUND_H

#include "film_mkv.h"

enum {
  FS_NONE = 0,      // no way out here: LG's own film player has to take the film
  FS_LG,            // LG's in-process player decodes it or passes it on
  FS_TRUEHD         // packed by film_mat.c, out through truehd_out.c
};
int  sound_way(const FilmTrack *t);
// As audio_kind.h knows it: "eac3", "truehd". `frame` (may be NULL): one of its frames, which
// tells DTS-HD from DTS.
const char *sound_codec(const FilmTrack *t, const uint8_t *frame, size_t n);

// 1 = there is Atmos in this frame (an MKV block): Dolby Digital Plus with joint object
// coding, or TrueHD with its fourth substream. A TrueHD block has to be one that
// mat_begins() takes.
int  sound_atmos(const FilmTrack *t, const uint8_t *frame, size_t n);

// The part of LG's load call that tells of an FS_LG track, to go inside "contents":
// "\"immersive\":\"ATMOS\",\"ac3PlusInfo\":{...}," and its name for "codec". 0 = it did not fit.
int  sound_load(const FilmTrack *t, int atmos, char *codec, size_t nCodec, char *dst, size_t size);

#endif
