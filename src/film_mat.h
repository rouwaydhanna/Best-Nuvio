// TrueHD as HDMI carries it: packed into MAT frames, each with the head of an IEC 61937
// burst, one every 20 ms whatever the sound needs. LG's sound sink passes them on as they
// are and the soundbar unpacks them, Atmos and all (truehd_out.h).
//
// Derived from FFmpeg's libavformat/spdifenc.c (LGPL 2.1 or later; Bartlomiej Wolowiec,
// Anssi Hannula, Carl Eugen Hoyos), which works out from the stamps in the stream how much
// room to leave between its pieces.
#ifndef NV_FILM_MAT_H
#define NV_FILM_MAT_H

#include <stddef.h>
#include <stdint.h>

#define MAT_BURST 61440          // bytes on the wire, 20 ms at 192 kHz with 8 channels of 16 bits
#define MAT_NS    20000000ll

typedef struct {
  uint8_t  burst[MAT_BURST];     // being filled; its head included
  unsigned filled;               // of the MAT frame
  uint16_t lastIn, out;          // stamps, in samples
  int      lastSize, perUnit, outKnown, lead;
  int64_t  ns;                   // when the burst being filled is heard; -1 = nothing yet
  unsigned odd;                  // stamps that made no sense
} FilmMat;

void mat_start(FilmMat *m);      // at the beginning and after every jump

// One access unit of the film (an MKV block), heard at `ns`. Every burst it completes goes
// to `out`, which returns 0 to stop. 0 = stopped, or not TrueHD this can pack: begin only
// at a unit where mat_begins() says so.
int  mat_put(FilmMat *m, const uint8_t *unit, size_t n, int64_t ns,
             int (*out)(void *u, const uint8_t *burst, int64_t ns), void *u);
int  mat_begins(const uint8_t *unit, size_t n);   // 1 = a decoder can start here

#endif
