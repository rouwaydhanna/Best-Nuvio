// See film_mat.h.
#include "film_mat.h"
#include <string.h>

#define HEAD    8                // of the burst: two words of sync, what is in it, its length
#define FRAME   61424            // a MAT frame; the 8 bytes left over stay empty
#define SPACING 2560             // room of one unit: 1/1200 s

static const uint8_t START[20] = {
  0x07, 0x9E, 0x00, 0x03, 0x84, 0x01, 0x01, 0x01, 0x80, 0x00, 0x56, 0xA5, 0x3B, 0xF4, 0x81, 0x83, 0x49, 0x80, 0x77, 0xE0 };
static const uint8_t MIDDLE[12] = {
  0xC3, 0xC1, 0x42, 0x49, 0x3B, 0xFA, 0x82, 0x83, 0x49, 0x80, 0x77, 0xE0 };
static const uint8_t END[16] = {
  0xC3, 0xC2, 0xC0, 0xC4, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x97, 0x11 };
static const struct { unsigned at, len; const uint8_t *code; } MARK[3] = {
  { 0, sizeof START, START }, { 30708, sizeof MIDDLE, MIDDLE }, { FRAME - sizeof END, sizeof END, END } };

typedef struct { uint16_t in, out; int hasOut, perUnit; } Stamps;

static unsigned word(const uint8_t *p) { return (unsigned)(p[0] << 8 | p[1]); }

static int stamps(const uint8_t *unit, size_t n, Stamps *s) {
  memset(s, 0, sizeof *s);
  if (n < 10) return 0;
  s->in = (uint16_t)word(unit + 2);
  const uint8_t *d = unit + 4;
  n -= 4;
  if (d[0] != 0xf8 || d[1] != 0x72 || d[2] != 0x6f) return 1;            // no head on this one
  if (d[3] != 0xba) return 0;                                            // MLP of a DVD-Audio: not a film's
  if (d[4] >> 7) return 0;                                               // 44.1 kHz and its multiples
  s->perUnit = 40 << (d[4] >> 4 & 3);
  if (n < 27) return 1;
  size_t at = 28 + (d[25] & 1 ? 2 + (size_t)(d[26] >> 4) * 2 : 0);
  // A word for each stream in it, or two, and then the first one's block. Its restart head
  // has the stamp.
  for (int i = d[16] >> 4; i > 0; i--) {
    if (at + 2 > n) return 1;
    at += d[at] & 0x80 ? 4 : 2;
  }
  if (!(d[16] >> 4) || at + 4 > n) return 1;
  const uint32_t v = (uint32_t)word(d + at) << 16 | word(d + at + 2);
  if (!(v >> 31) || !(v >> 30 & 1) || (v >> 17 & 0x1fff) != 0x31ea >> 1) return 1;
  s->out = (uint16_t)v;
  s->hasOut = 1;
  return 1;
}

int mat_begins(const uint8_t *unit, size_t n) {
  Stamps s;
  return stamps(unit, n, &s) && s.perUnit;
}

void mat_start(FilmMat *m) {
  static const uint8_t head[HEAD] = { 0xf8, 0x72, 0x4e, 0x1f, 0x00, 0x16, 0xef, 0xf0 };
  memset(m, 0, sizeof *m);
  memcpy(m->burst, head, HEAD);
  m->ns = -1;
}

static int one(FilmMat *m, const uint8_t *unit, size_t n, int64_t ns,
               int (*out)(void *u, const uint8_t *burst, int64_t ns), void *u) {
  uint8_t *frame = m->burst + HEAD;
  Stamps s;
  int pad = 0, broke = 0, next, size = (int)n;
  size_t left = n;
  if (n > 32768 || !stamps(unit, n, &s)) return 0;
  if (s.perUnit) m->perUnit = s.perUnit;
  if (!m->perUnit) return 0;
  if (m->ns < 0) m->ns = ns;
  const int perSample = SPACING / m->perUnit;

  m->out = (uint16_t)(m->out + m->perUnit);
  if (s.hasOut) {
    if (m->outKnown && s.out != m->out) {
      // Two scenes put together on the disc: the stamps jump. The room between them is what
      // keeps the distance of "goes in" and "comes out" as it was.
      const int lead = (int16_t)(uint16_t)(s.out - m->perUnit - s.in);
      broke = 1;
      pad = (m->lastSize ? SPACING - m->lastSize : 0) + (m->lead - lead) * perSample;
    }
    m->out = s.out;
    m->outKnown = 1;
  }
  if (m->lastSize && !broke) pad = (uint16_t)(s.in - m->lastIn) * perSample - m->lastSize;
  if (pad < 0 || pad > FRAME * 2) { pad = 0; m->odd++; }
  if (m->outKnown) m->lead = (int16_t)(uint16_t)(m->out - m->perUnit - s.in);

  for (next = 0; m->filled > MARK[next].at; ) next++;
  while (pad || left || MARK[next].at == m->filled) {
    if (MARK[next].at == m->filled) {
      int len = (int)MARK[next].len;
      memcpy(frame + m->filled, MARK[next].code, (size_t)len);
      m->filled += (unsigned)len;
      if (++next == 3) {
        next = 0;
        m->filled = 0;
        const int go = out(u, m->burst, m->ns);
        m->ns += MAT_NS;
        if (!go) return 0;
        len += MAT_BURST - FRAME;                       // the gap between bursts is room too
      }
      const int k = len < pad ? len : pad;              // the marks count as room, or as the unit
      pad -= k;
      size += len - k;
    }
    const int room = (int)(MARK[next].at - m->filled);
    if (pad) {
      const int k = room < pad ? room : pad;
      memset(frame + m->filled, 0, (size_t)k);
      m->filled += (unsigned)k;
      pad -= k;
      if (pad) continue;
    }
    if (left) {
      size_t k = MARK[next].at - m->filled;
      if (k > left) k = left;
      memcpy(frame + m->filled, unit + n - left, k);
      m->filled += (unsigned)k;
      left -= k;
    }
  }
  m->lastSize = size;
  m->lastIn = s.in;
  return 1;
}

// Some files put several units into a block. Each begins with its length, in words.
int mat_put(FilmMat *m, const uint8_t *unit, size_t n, int64_t ns,
            int (*out)(void *u, const uint8_t *burst, int64_t ns), void *u) {
  for (int i = 0; n; i++) {
    size_t k = n >= 2 ? (size_t)(word(unit) & 0xfff) * 2 : 0;
    if (k < 10 || k > n) { if (i) return 1; k = n; }        // a tail that is none
    if (!one(m, unit, k, ns + i * 1000000000ll / 1200, out, u)) return 0;
    unit += k; n -= k;
  }
  return 1;
}
