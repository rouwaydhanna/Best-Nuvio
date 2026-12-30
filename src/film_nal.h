// A film's pictures as LG's player takes them: the stream a disc or a broadcast has, with
// start codes and the decoder's settings in front of every keyframe (an MKV keeps those in
// its header and gives lengths instead).
//
// On the way the picture is cut down to what the TV's decoder reads: one layer. The second
// Dolby Vision layer of a Blu-ray copy goes, its data is rewritten (film_rpu.h), and HDR10+
// data, which LG has no use for and stumbles over (Kodi leaves it out too), goes as well.
#ifndef NV_FILM_NAL_H
#define NV_FILM_NAL_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
  int      hevc, lenSize;       // HEVC or H.264; bytes of a length
  int      toOne;               // profile 7: make it 8.1
  uint8_t *sets; size_t nSets;  // the decoder's settings, behind start codes
  uint8_t *buf; size_t room;
  unsigned data, refused;       // pictures with Dolby Vision data; those it could not rewrite
} FilmNal;

typedef struct { int data, second, profile; } NalDolby;   // what one picture says about it

// `priv`: the track's CodecPrivate (hvcC or avcC). 0 = not one of those.
int  nal_open(FilmNal *f, int hevc, const uint8_t *priv, int n);
void nal_close(FilmNal *f);
NalDolby nal_dolby(const FilmNal *f, const uint8_t *in, size_t n);

// One picture; `*out` is good until the next call. Returns its length, 0 = nothing left of
// it or damaged.
size_t nal_make(FilmNal *f, const uint8_t *in, size_t n, int key, const uint8_t **out);

#endif
