// Dolby Vision from a Blu-ray copy, made fit for one picture layer.
//
// A Blu-ray's Dolby Vision (profile 7) is two pictures: the HDR10 one and a small second
// layer, with data for every picture (the RPU, HEVC NAL unit type 62) that says how to put
// the two together and how bright each scene is. A TV's own decoder takes one layer. So the
// second layer is left out (film_nal.c) and the data is rewritten here to profile 8.1: "an
// HDR10 picture, with the brightness of each scene beside it".
//
// What is lost: the extra detail a full second layer (FEL) carries. The brightness data,
// which is what Dolby Vision on a TV works with, stays bit for bit.
#ifndef NV_FILM_RPU_H
#define NV_FILM_RPU_H

#include <stdint.h>

#define RPU_MAX 4096   // most are 150 to 400 bytes

// `nal`: the whole NAL unit (7c 01 19 ...), without a start code. Writes the new one, also
// whole, and returns its length; 0 when the data is not a profile 7 or 8 RPU in one piece
// (its checksum is wrong, a part this does not know). Such a picture then plays as HDR10.
int rpu_to_81(const uint8_t *nal, int n, uint8_t *out, int max);

// Which profile the data itself says: 5 (colours of its own), 7 (two layers), 8, or 0 when
// it can't be told. For files whose header leaves Dolby Vision out.
int rpu_profile(const uint8_t *nal, int n);

#endif
