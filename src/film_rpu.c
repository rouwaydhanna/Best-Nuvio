// See film_rpu.h. The order of the fields is that of quietvoid's dovi_tool (its library
// dolby_vision, MIT), and so is what the conversion changes (its mode 2); written anew in
// C, because the TV build has no Rust. tests/film_rpu.sh holds the two against each other.
//
// The new data is written while the old is read, bit by bit: everything that stays is
// copied as it is, so a field this file has no name for can't get lost.
#include "film_rpu.h"
#include <string.h>

typedef struct { const uint8_t *b; int bits, at, bad; } In;     // `bits` in all, `at` is next
typedef struct { uint8_t *b; int bits, at, off; } Out;          // `off`: read along, write nothing

static uint32_t get(In *in, int n) {
  uint32_t v = 0;
  if (n > in->bits - in->at) { in->bad = 1; in->at = in->bits; return 0; }
  for (; n > 0; n--, in->at++) v = v << 1 | (uint32_t)(in->b[in->at >> 3] >> (7 - (in->at & 7)) & 1);
  return v;
}
static void put(Out *o, uint32_t v, int n) {
  if (o->off) return;
  for (n--; n >= 0; n--, o->at++) {
    if (o->at >= o->bits) continue;     // counted on, so that the end sees it did not fit
    if (!(o->at & 7)) o->b[o->at >> 3] = 0;
    o->b[o->at >> 3] |= (uint8_t)((v >> n & 1) << (7 - (o->at & 7)));
  }
}
static uint32_t copy(In *in, Out *o, int n) {
  const uint32_t v = get(in, n);
  put(o, v, n);
  return v;
}
// The "ue" of the HEVC standard: as many zeros as the number has bits, less one, before it.
// "se" is written the same way, so a signed one is copied with this too.
static uint32_t ue(In *in, Out *o) {
  int zeros = 0;
  while (!get(in, 1)) if (in->bad || ++zeros > 31) { in->bad = 1; return 0; }
  const uint32_t rest = get(in, zeros);
  put(o, 1, zeros + 1);
  put(o, rest, zeros);
  return (1u << zeros) - 1 + rest;
}
static void putUe(Out *o, uint32_t v) {
  int bits = 0;
  while ((v + 1) >> bits) bits++;
  put(o, v + 1, 2 * bits - 1);
}

static uint32_t crc32mpeg(const uint8_t *p, int n) {
  uint32_t c = 0xffffffffu;
  while (n-- > 0) {
    c ^= (uint32_t)*p++ << 24;
    for (int i = 0; i < 8; i++) c = c & 0x80000000u ? c << 1 ^ 0x04c11db7u : c << 1;
  }
  return c;
}

typedef struct {
  int whole;                      // coefficients come with a whole part (type 0)
  int frac;                       // bits of the part behind the point
  int blBits, elBits;
  int two;                        // there is a second layer, and data on how to add it
  int brief;                      // the colour part is the short kind
  int light, before;              // brightness data follows; the mapping is that of an earlier one
} Head;

static void head(In *in, Out *o, Head *h) {
  if (copy(in, o, 6) != 2) in->bad = 1;                        // rpu_type
  const uint32_t format = copy(in, o, 11);
  if (copy(in, o, 4) != 1) in->bad = 1;                        // profile 7 and 8 alike
  if (copy(in, o, 4) != 0) in->bad = 1;                        // level
  if (!copy(in, o, 1) || format & 0x700) { in->bad = 1; return; }
  copy(in, o, 1);
  const uint32_t type = copy(in, o, 2);
  if (type > 1) in->bad = 1;
  h->whole = type == 0;
  h->frac = type == 0 ? (int)ue(in, o) : 32;
  if (h->frac > 32 || (h->whole && h->frac > 23)) in->bad = 1;
  copy(in, o, 3);
  const uint32_t bl = ue(in, o), el = ue(in, o) & 0xff, both = ue(in, o);
  if (bl != 2 || el != 2 || both > 6) in->bad = 1;             // ten bits, as every film has
  h->blBits = 10; h->elBits = 10;
  copy(in, o, 1);
  h->brief = copy(in, o, 3) == 1;
  const uint32_t smaller = get(in, 1); put(o, 0, 1);
  h->two = !get(in, 1); put(o, 1, 1);                          // there is none any more
  if (h->two && smaller && both != 4) in->bad = 1;             // profile 4: the picture isn't HDR10
  h->light = (int)copy(in, o, 1);
  h->before = (int)copy(in, o, 1);
  if (h->before) ue(in, o);
}

static void number(In *in, Out *o, const Head *h) {
  if (h->whole) ue(in, o);
  copy(in, o, h->frac);
}

// How the picture's values become the film's: a curve for each of the three planes. A full
// second layer (returned as 1) was made for these curves and they for it, so without it
// they go too, and a straight line stands in for each.
static int mapping(In *in, Out *o, const Head *h, int straight) {
  int pieces[3], full = 0;
  Out none = { .off = 1 }, *c = straight ? &none : o;
  for (int i = 0; i < 3; i++) if (ue(in, o)) if (i) in->bad = 1;       // id, colour space, chroma
  for (int i = 0; i < 3; i++) {
    pieces[i] = (int)ue(in, c) + 1;
    if (pieces[i] > 8) { in->bad = 1; return 0; }
    for (int k = 0; k <= pieces[i]; k++) copy(in, c, h->blBits);
    if (straight) { putUe(o, 0); put(o, 0, h->blBits); put(o, 1023, h->blBits); }
  }
  if (h->two) {
    if (get(in, 3)) in->bad = 1;
    get(in, h->blBits); get(in, h->blBits);
  }
  ue(in, &none); ue(in, &none);                                // one part, not a grid of them
  putUe(o, 0); putUe(o, 0);
  for (int i = 0; i < 3; i++) {
    for (int k = 0; k < pieces[i] && !in->bad; k++) {
      const uint32_t kind = ue(in, c);
      if (kind == 0) {                                         // a polynomial
        const uint32_t order = ue(in, c);
        if (order > 1 || (order == 0 && copy(in, c, 1))) in->bad = 1;
        for (uint32_t j = 0; j < order + 2 && !in->bad; j++) number(in, c, h);
      } else if (kind == 1) {                                  // all three planes together
        const uint32_t order = copy(in, c, 2);
        if (order > 2) in->bad = 1;
        for (uint32_t j = 0; j < 1 + 7 * (order + 1) && !in->bad; j++) number(in, c, h);
      } else in->bad = 1;
    }
    if (straight) {                                            // y = 0 + 1 x
      putUe(o, 0); putUe(o, 0); put(o, 0, 1);
      if (h->whole) putUe(o, 0);
      put(o, 0, h->frac);
      if (h->whole) { putUe(o, 1); put(o, 0, h->frac); }
      else put(o, 0x3f800000, h->frac);                        // 1.0 as a float
    }
  }
  // The second layer's own numbers. A layer that adds nothing (MEL) has them all zero but
  // for a 1 per plane; anything else is a full one.
  if (h->two) for (int i = 0; i < 3; i++) {
    if (get(in, h->elBits)) full = 1;
    if (h->whole && ue(in, &none) != 1) full = 1;
    if (get(in, h->frac)) full = 1;
    for (int k = 0; k < 2; k++) {
      if (h->whole && ue(in, &none)) full = 1;
      if (get(in, h->frac)) full = 1;
    }
  }
  return full;
}

static void align(In *in, Out *o) {
  while (in->at & 7) if (get(in, 1)) in->bad = 1;
  while (!o->off && o->at & 7) put(o, 0, 1);
}

// The brightness data proper: blocks with a length, a level and what is in them.
static void blocks(In *in, Out *o) {
  const uint32_t n = ue(in, o);
  if (n > 255) in->bad = 1;
  align(in, o);
  for (uint32_t i = 0; i < n && !in->bad; i++) {
    const uint32_t len = ue(in, o);
    copy(in, o, 8);
    for (uint32_t k = 0; k < len && !in->bad; k++) copy(in, o, 8);
  }
}

static void light(In *in, Out *o, const Head *h) {
  // From the picture's colours to the eye's, for an HDR10 picture (BT.2020, PQ).
  static const uint16_t rgb[9] = { 9574, 0, 13802, 9574, 65536 - 1540, 65536 - 5348, 9574, 17610, 0 };
  static const uint32_t offset[3] = { 16777216, 134217728, 134217728 };
  static const uint16_t lms[9] = { 7222, 8771, 390, 2654, 12430, 1300, 0, 422, 15962 };
  for (int i = 0; i < 3; i++) ue(in, o);
  if (!h->brief) {
    for (int i = 0; i < 9; i++) { get(in, 16); put(o, rgb[i], 16); }
    for (int i = 0; i < 3; i++) { get(in, 32); put(o, offset[i], 32); }
    for (int i = 0; i < 9; i++) { get(in, 16); put(o, lms[i], 16); }
    for (int i = 0; i < 3; i++) copy(in, o, 16);               // how light is coded
    copy(in, o, 32);
    copy(in, o, 5);
    get(in, 2); put(o, 0, 2);                                  // the colours: YCbCr
    copy(in, o, 4);
    for (int i = 0; i < 2; i++) copy(in, o, 12);
    copy(in, o, 10);
  }
  blocks(in, o);
  if (in->bits - in->at >= 16) blocks(in, o);                  // the newer kind (CM v4.0)
}

// The data without the bytes that keep it from looking like a start code.
static int plain(const uint8_t *nal, int n, uint8_t *raw) {
  int len = 0;
  if (n < 12 || n > RPU_MAX || (nal[0] >> 1 & 63) != 62) return 0;
  for (int i = 2; i < n; i++)                                  // 00 00 03 stands for 00 00
    if (!(i >= 4 && nal[i] == 3 && !nal[i - 1] && !nal[i - 2])) raw[len++] = nal[i];
  while (len && !raw[len - 1]) len--;
  return len >= 7 && raw[0] == 0x19 && raw[len - 1] == 0x80 ? len : 0;
}

int rpu_profile(const uint8_t *nal, int n) {
  uint8_t raw[RPU_MAX];
  Out none = { .off = 1 };
  const int len = plain(nal, n, raw);
  if (!len) return 0;
  In in = { raw, len * 8, 8, 0 };
  if (get(&in, 6) != 2 || get(&in, 11) & 0x700) return 0;
  const uint32_t own = get(&in, 4);
  get(&in, 4);
  if (!get(&in, 1)) return 0;
  get(&in, 1);
  if (!get(&in, 2)) ue(&in, &none);
  get(&in, 2);
  const uint32_t full = get(&in, 1);
  ue(&in, &none); ue(&in, &none); ue(&in, &none);
  get(&in, 4);
  const uint32_t smaller = get(&in, 1), one = get(&in, 1);
  if (in.bad) return 0;
  if (own == 0) return full ? 5 : 0;
  return own == 1 ? smaller && !one ? 7 : 8 : 0;
}

int rpu_to_81(const uint8_t *nal, int n, uint8_t *out, int max) {
  uint8_t raw[RPU_MAX], made[RPU_MAX];
  int len = plain(nal, n, raw);
  if (!len) return 0;
  const int body = len - 5;
  const uint8_t *s = raw + body;
  if (crc32mpeg(raw + 1, body - 1) != ((uint32_t)s[0] << 24 | (uint32_t)s[1] << 16 | (uint32_t)s[2] << 8 | s[3])) return 0;

  In in = { raw, body * 8, 8, 0 };
  Out o = { made, (RPU_MAX - 5) * 8, 0, 0 };
  Head h = {0};
  put(&o, 0x19, 8);
  head(&in, &o, &h);
  if (in.bad) return 0;
  if (!h.before) {
    In peek = in;                                              // which kind it is stands at its end
    Out none = { .off = 1 };
    const int full = mapping(&peek, &none, &h, 0);
    mapping(&in, &o, &h, full);
  }
  if (h.light && !in.bad) light(&in, &o, &h);
  while (!in.bad && in.at & 7) if (get(&in, 1)) in.bad = 1;
  while (!in.bad && in.at < in.bits) copy(&in, &o, 1);         // something behind it: as it is
  while (o.at & 7) put(&o, 0, 1);
  if (in.bad || o.at > o.bits) return 0;

  len = o.at / 8;
  const uint32_t c = crc32mpeg(made + 1, len - 1);
  for (int i = 0; i < 4; i++) made[len++] = (uint8_t)(c >> (24 - 8 * i));
  made[len++] = 0x80;
  if (max < 2) return 0;
  int w = 2, zeros = 0;
  out[0] = nal[0]; out[1] = nal[1];
  for (int i = 0; i < len; i++) {
    if (zeros >= 2 && made[i] <= 3) { if (w >= max) return 0; out[w++] = 3; zeros = 0; }
    if (w >= max) return 0;
    out[w++] = made[i];
    zeros = made[i] ? 0 : zeros + 1;
  }
  return w;
}
