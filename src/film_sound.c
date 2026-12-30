// See film_sound.h.
//
// How LG's player is told about a codec follows Kodi's MediaPipelineWebOS.cpp
// (https://github.com/xbmc/xbmc, copyright (C) 2026 Team Kodi, GPL-2.0-or-later).
#ifndef _GNU_SOURCE
#define _GNU_SOURCE   // memmem
#endif
#include "film_sound.h"
#include <stdio.h>
#include <string.h>

static int is(const FilmTrack *t, const char *codec) { return !strncmp(t->codec, codec, strlen(codec)); }

int sound_way(const FilmTrack *t) {
  if (t->kind != FT_AUDIO || t->packed) return FS_NONE;
  if (is(t, "A_TRUEHD")) return t->rate % 48000 ? FS_NONE : FS_TRUEHD;     // the bursts are cut for 48 kHz and its doubles
  if (is(t, "A_AC3") || is(t, "A_EAC3") || is(t, "A_DTS") || is(t, "A_MPEG/L3")) return FS_LG;
  if (is(t, "A_AAC")) return t->nPriv >= 2 ? FS_LG : FS_NONE;
  return FS_NONE;
}

const char *sound_codec(const FilmTrack *t, const uint8_t *frame, size_t n) {
  static const struct { const char *file, *name; } K[] = {
    { "A_TRUEHD", "truehd" }, { "A_EAC3", "eac3" }, { "A_AC3", "ac3" }, { "A_DTS/MA", "dts_hd_ma" }, { "A_DTS", "dts" }, { "A_AAC", "aac" },
    { "A_MPEG/L3", "mp3" }, { "A_FLAC", "flac" }, { "A_OPUS", "opus" }, { "A_PCM", "pcm" }, { "A_VORBIS", "vorbis" } };
  static const uint8_t HD[4] = { 0x64, 0x58, 0x20, 0x25 };    // begins what DTS-HD adds to DTS
  if (!strcmp(t->codec, "A_DTS") && frame && n > 4 && memmem(frame, n, HD, 4)) return "dts_hd_ma";
  for (size_t i = 0; i < sizeof K / sizeof K[0]; i++) if (is(t, K[i].file)) return K[i].name;
  return "";
}

// --- Atmos -----------------------------------------------------------------------------

typedef struct { const uint8_t *p; size_t n, at; } Bits;     // `at` and `n` in bits
static unsigned bits(Bits *b, int n) {
  unsigned v = 0;
  for (; n > 0; n--, b->at++) v = v << 1 | (b->at < b->n ? b->p[b->at >> 3] >> (7 - (b->at & 7)) & 1u : 0u);
  return v;
}
static void maybe(Bits *b, int n) { if (bits(b, 1)) bits(b, n); }     // a flag, and `n` bits if it is set

// One frame of Dolby Digital Plus, up to the additional information at the end of its head
// (ETSI TS 102 366, annex E.1.2), where the object coding is announced.
static int objects(const uint8_t *p, size_t n) {
  static const int BLOCKS[4] = { 1, 2, 3, 6 };
  Bits b = { p, n * 8, 16 };
  const int kind = (int)bits(&b, 2);
  bits(&b, 3 + 11);
  const int rate = (int)bits(&b, 2), count = (int)bits(&b, 2), blocks = rate == 3 ? 6 : BLOCKS[count];
  const int mode = (int)bits(&b, 3), lfe = (int)bits(&b, 1), id = (int)bits(&b, 5);
  if (id <= 10 || id > 16) return 0;                          // plain Dolby Digital
  for (int k = mode ? 1 : 2; k > 0; k--) { bits(&b, 5); maybe(&b, 8); }
  if (kind == 1) maybe(&b, 16);
  if (bits(&b, 1)) {                                          // how to mix it
    if (mode > 2) bits(&b, 2);
    if ((mode & 1) && mode > 2) bits(&b, 6);
    if (mode & 4) bits(&b, 6);
    if (lfe) maybe(&b, 5);
    if (kind == 0) {
      for (int k = mode ? 1 : 2; k > 0; k--) maybe(&b, 6);
      maybe(&b, 6);
      switch (bits(&b, 2)) {
        case 1: bits(&b, 5); break;
        case 2: bits(&b, 12); break;
        case 3: { const int len = (int)bits(&b, 5); b.at += (size_t)(8 * (len + 2)); break; }     // its length counts from itself
        default: break;
      }
      if (mode < 2) for (int k = mode ? 1 : 2; k > 0; k--) maybe(&b, 14);
      if (bits(&b, 1)) {
        if (blocks == 1) bits(&b, 5);
        else for (int k = 0; k < blocks; k++) maybe(&b, 5);
      }
    }
  }
  if (bits(&b, 1)) {                                          // what it is
    bits(&b, 5);
    if (mode == 2) bits(&b, 4);
    if (mode >= 6) bits(&b, 2);
    for (int k = mode ? 1 : 2; k > 0; k--) maybe(&b, 8);
    if (rate < 3) bits(&b, 1);
  }
  if (kind == 0 && blocks != 6) bits(&b, 1);
  if (kind == 2 && (blocks == 6 || bits(&b, 1))) bits(&b, 6);
  if (!bits(&b, 1) || b.at + 6 + 16 > b.n) return 0;
  if (bits(&b, 6) < 1) return 0;                              // fewer than two bytes of it
  bits(&b, 7);
  return (int)bits(&b, 1);
}

int sound_atmos(const FilmTrack *t, const uint8_t *f, size_t n) {
  if (is(t, "A_TRUEHD"))                                      // the head of a major sync, 4 bytes in
    return n >= 32 && f[4] == 0xf8 && f[5] == 0x72 && f[6] == 0x6f && f[7] == 0xba && f[20] >> 4 == 4 && f[21] >> 7;
  if (!is(t, "A_EAC3") && !is(t, "A_AC3")) return 0;
  while (n >= 8 && f[0] == 0x0b && f[1] == 0x77) {            // a block may hold several frames of the same moment
    const size_t size = ((size_t)(f[2] & 7) << 8 | f[3]) * 2 + 2;
    if (objects(f, size < n ? size : n)) return 1;
    if (size >= n) break;
    f += size; n -= size;
  }
  return 0;
}

// --- telling LG's player -----------------------------------------------------------------

int sound_load(const FilmTrack *t, int atmos, char *codec, size_t nCodec, char *dst, size_t size) {
  static const int RATES[16] = { 96000, 88200, 64000, 48000, 44100, 32000, 24000, 22050, 16000, 12000, 11025, 8000, 7350 };
  const char *name = is(t, "A_EAC3") ? "AC3 PLUS" : is(t, "A_AC3") ? "AC3" : is(t, "A_DTS") ? "DTS" : is(t, "A_AAC") ? "AAC" : "MP3";
  const int ch = t->channels > 0 ? t->channels : 2, hz = t->rate > 0 ? t->rate : 48000;
  int n = 0;
  dst[0] = 0;
  snprintf(codec, nCodec, "%s", name);
  if (is(t, "A_EAC3"))
    // With Atmos two channels more than there are, as Kodi asks for it.
    n = snprintf(dst, size, "%s\"ac3PlusInfo\":{\"channels\":%d,\"frequency\":%g},", atmos ? "\"immersive\":\"ATMOS\"," : "", ch + (atmos ? 2 : 0), hz / 1000.0);
  else if (is(t, "A_DTS")) n = snprintf(dst, size, "\"dtsInfo\":{\"channels\":%d,\"frequency\":%g},", ch, hz / 1000.0);
  else if (is(t, "A_AAC") && t->nPriv >= 2) {
    const int kind = t->priv[0] >> 3, at = (t->priv[0] & 7) << 1 | t->priv[1] >> 7;
    n = snprintf(dst, size, "\"aacInfo\":{\"channels\":%d,\"profile\":%d,\"format\":\"raw\",\"frequency\":%g},", ch, kind,
                 (RATES[at] ? RATES[at] : hz) / 1000.0);
  }
  return n >= 0 && (size_t)n < size;
}
