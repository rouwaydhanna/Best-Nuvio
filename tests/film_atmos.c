// See film_atmos.sh. Heads of Dolby Digital Plus frames written bit by bit as ETSI TS 102 366
// (annex E.1.2) lays them out, with every part that may stand before the note on Atmos.
#include "film_sound.h"
#include <stdio.h>
#include <string.h>

static uint8_t f[1024];
static int at, faults;
static void put(int n, unsigned v) { while (n-- > 0) { if (v >> n & 1) f[at / 8] |= (uint8_t)(0x80 >> at % 8); at++; } }

typedef struct { int kind, rate, count, mode, lfe, id, compress, mix, def, len, frame, info, more, more1, type; } Head;
// Writes one frame of 512 bytes at `from`.
static void frame(int from, Head h) {
  const int dual = h.mode ? 1 : 2, blocks = h.rate == 3 || h.count == 3 ? 6 : h.count == 2 ? 3 : h.count + 1;
  at = from * 8;
  put(16, 0x0b77); put(2, (unsigned)h.kind); put(3, 0); put(11, 255);
  put(2, (unsigned)h.rate); put(2, (unsigned)h.count);
  put(3, (unsigned)h.mode); put(1, (unsigned)h.lfe); put(5, (unsigned)h.id);
  for (int k = 0; k < dual; k++) { put(5, 27); put(1, (unsigned)h.compress); if (h.compress) put(8, 0xff); }
  if (h.kind == 1) { put(1, 1); put(16, 0xffff); }
  put(1, (unsigned)h.mix);
  if (h.mix) {
    if (h.mode > 2) put(2, 3);
    if ((h.mode & 1) && h.mode > 2) put(6, 0x3f);
    if (h.mode & 4) put(6, 0x3f);
    if (h.lfe) { put(1, 1); put(5, 31); }
    if (h.kind == 0) {
      for (int k = 0; k < dual; k++) { put(1, 1); put(6, 0x3f); }
      put(1, 1); put(6, 0x3f);
      put(2, (unsigned)h.def);
      if (h.def == 1) put(5, 31);
      if (h.def == 2) put(12, 0xfff);
      if (h.def == 3) { put(5, (unsigned)h.len); for (int k = 0; k < h.len + 2; k++) put(8, 0xff); }
      if (h.mode < 2) for (int k = 0; k < dual; k++) { put(1, 1); put(14, 0x3fff); }
      put(1, (unsigned)h.frame);
      if (h.frame) { if (blocks == 1) put(5, 31); else for (int k = 0; k < blocks; k++) { put(1, k & 1); if (k & 1) put(5, 31); } }
    }
  }
  put(1, (unsigned)h.info);
  if (h.info) {
    put(5, 31);
    if (h.mode == 2) put(4, 15);
    if (h.mode >= 6) put(2, 3);
    for (int k = 0; k < dual; k++) { put(1, 1); put(8, 0xff); }
    if (h.rate < 3) put(1, 1);
  }
  if (h.kind == 0 && blocks != 6) put(1, 1);
  if (h.kind == 2) { if (blocks != 6) put(1, 1); put(6, 0x3f); }
  put(1, (unsigned)h.more);
  if (h.more) { put(6, (unsigned)h.more1); put(7, 0); put(1, (unsigned)h.type); put(8, 16); }
}
static void is(int want, const char *codec, size_t n, const char *what) {
  FilmTrack t = { .kind = FT_AUDIO, .channels = 6, .rate = 48000 };
  snprintf(t.codec, sizeof t.codec, "%s", codec);
  const int got = sound_atmos(&t, f, n);
  if (got != want) faults++;
  printf("  %s  %s\n", got == want ? "ok  " : "FAIL", what);
}
int main(void) {
  const Head plain = { .count = 3, .mode = 7, .lfe = 1, .id = 16, .more = 1, .more1 = 1, .type = 1 };
  Head h = plain;
  int bad = 0, all = 0;
#define FRESH() memset(f, 0, sizeof f)
  FRESH(); frame(0, h); is(1, "A_EAC3", 512, "Dolby Digital Plus with Atmos");
  h.type = 0; FRESH(); frame(0, h); is(0, "A_EAC3", 512, "the same without");
  h = plain; h.more = 0; FRESH(); frame(0, h); is(0, "A_EAC3", 512, "nothing added");
  h = plain; h.id = 8; FRESH(); frame(0, h); is(0, "A_AC3", 512, "plain Dolby Digital");
  h = plain; h.more = 0; FRESH(); frame(0, h); h = plain; h.kind = 1; frame(512, h);
  is(1, "A_EAC3", 1024, "announced in the second frame of a block (7.1)");
  is(0, "A_EAC3", 522, "which is cut off in its head");
  is(0, "A_EAC3", 0, "nothing at all");
  // Every mixture of the parts in front of it, with their bits set, so a part misread shows.
  for (int kind = 0; kind < 3; kind++) for (int count = 0; count < 4; count++) for (int mode = 0; mode < 8; mode++)
    for (int bits = 0; bits < 32; bits++) for (int def = 0; def < 4; def++) for (int type = 0; type < 2; type++) {
      h = (Head){ .kind = kind, .count = count, .mode = mode, .lfe = bits & 1, .id = 16, .compress = bits >> 1 & 1, .mix = bits >> 2 & 1, .def = def,
                  .len = (mode * 5 + bits) & 31, .frame = bits >> 3 & 1, .info = bits >> 4, .more = 1, .more1 = 1, .type = type };
      FilmTrack t = { .kind = FT_AUDIO, .codec = "A_EAC3" };
      FRESH(); frame(0, h);
      all++; bad += sound_atmos(&t, f, 512) != type;
    }
  if (bad) faults++;
  printf("  %s  %d heads of all kinds, %d misread\n", bad ? "FAIL" : "ok  ", all, bad);
  FRESH(); memcpy(f + 4, "\xf8\x72\x6f\xba", 4); f[20] = 0x40; f[21] = 0x80;
  is(1, "A_TRUEHD", 200, "TrueHD with its fourth part for Atmos");
  f[20] = 0x30; is(0, "A_TRUEHD", 200, "TrueHD 7.1");
  f[20] = 0x40; f[7] = 0xbb; is(0, "A_TRUEHD", 200, "MLP");
  puts(faults ? "FAILED" : "PASS");
  return faults;
}
