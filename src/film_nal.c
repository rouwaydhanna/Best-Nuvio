// See film_nal.h.
#include "film_nal.h"
#include "film_rpu.h"
#include <stdlib.h>
#include <string.h>

static const uint8_t START[4] = { 0, 0, 0, 1 };

static int addSet(FilmNal *f, const uint8_t *p, size_t n) {
  uint8_t *more = realloc(f->sets, f->nSets + 4 + n);
  if (!more) return 0;
  f->sets = more;
  memcpy(more + f->nSets, START, 4);
  memcpy(more + f->nSets + 4, p, n);
  f->nSets += 4 + n;
  return 1;
}
// `count` settings, each behind its length. Returns where they end, NULL when cut short.
static const uint8_t *addSets(FilmNal *f, const uint8_t *p, const uint8_t *end, int count) {
  while (count-- > 0) {
    if (end - p < 2) return NULL;
    const size_t n = (size_t)(p[0] << 8 | p[1]);
    p += 2;
    if ((size_t)(end - p) < n) return NULL;
    if (n && !addSet(f, p, n)) return NULL;
    p += n;
  }
  return p;
}

int nal_open(FilmNal *f, int hevc, const uint8_t *priv, int n) {
  const uint8_t *end = priv + n, *p;
  memset(f, 0, sizeof *f);
  f->hevc = hevc;
  if (hevc) {
    if (n < 23 || priv[0] != 1) return 0;
    f->lenSize = (priv[21] & 3) + 1;
    p = priv + 23;
    for (int i = 0; i < priv[22]; i++) {
      if (end - p < 3) goto bad;
      const int count = p[1] << 8 | p[2];
      if (!(p = addSets(f, p + 3, end, count))) goto bad;
    }
  } else {
    if (n < 7 || priv[0] != 1) return 0;
    f->lenSize = (priv[4] & 3) + 1;
    if (!(p = addSets(f, priv + 6, end, priv[5] & 31)) || p >= end) goto bad;
    if (!addSets(f, p + 1, end, *p)) goto bad;
  }
  if (f->nSets) return 1;
bad:
  nal_close(f);
  return 0;
}
void nal_close(FilmNal *f) {
  free(f->sets); free(f->buf);
  memset(f, 0, sizeof *f);
}

static int type(const FilmNal *f, const uint8_t *p) { return f->hevc ? p[0] >> 1 & 63 : p[0] & 31; }

// The next one in a picture. 0 = none, or damaged.
static size_t unit(const FilmNal *f, const uint8_t **p, const uint8_t *end, const uint8_t **nal) {
  size_t n = 0;
  if (end - *p <= f->lenSize) return 0;
  for (int i = 0; i < f->lenSize; i++) n = n << 8 | *(*p)++;
  if (n < 2 || n > (size_t)(end - *p)) return 0;
  *nal = *p;
  *p += n;
  return n;
}

NalDolby nal_dolby(const FilmNal *f, const uint8_t *in, size_t n) {
  NalDolby r = {0};
  const uint8_t *end = in + n, *nal;
  size_t k;
  if (!f->hevc) return r;
  while ((k = unit(f, &in, end, &nal))) {
    if (type(f, nal) == 63) r.second = 1;
    if (type(f, nal) == 62 && k <= RPU_MAX) { r.data = 1; r.profile = rpu_profile(nal, (int)k); }
  }
  return r;
}

// Notes beside the picture (SEI), each with a kind and a length. HDR10+ is one of the kind
// "registered by country": USA, Samsung's number, use 1, application 4. Copies all but those
// into `out`; returns the new length, 0 when nothing else was in it.
static size_t withoutHdr10plus(const uint8_t *in, size_t n, uint8_t *out) {
  // The numbers tell lengths without the bytes that avoid start codes, so off they go first.
  uint8_t *raw = malloc(n), *keep = malloc(n);
  size_t len = 0, w = 0, at = 0, kept = 0;
  int found = 0;
  if (!raw || !keep) goto as_it_is;
  for (size_t i = 2; i < n; i++)
    if (!(i >= 4 && in[i] == 3 && !in[i - 1] && !in[i - 2])) raw[len++] = in[i];
  while (len && !raw[len - 1]) len--;
  while (at + 2 < len) {
    const size_t from = at;
    unsigned kind = 0, size = 0;
    while (at < len && raw[at] == 255) { kind += 255; at++; }
    if (at < len) kind += raw[at++];
    while (at < len && raw[at] == 255) { size += 255; at++; }
    if (at < len) size += raw[at++];
    if (size > len - at) goto as_it_is;
    static const uint8_t plus[7] = { 0xb5, 0, 0x3c, 0, 1, 4 };
    if (kind == 4 && size >= 6 && !memcmp(raw + at, plus, 6)) found = 1;
    else { memcpy(keep + kept, raw + from, at + size - from); kept += at + size - from; }
    at += size;
  }
  if (!found) goto as_it_is;
  if (kept) {
    keep[kept++] = 0x80;
    out[w++] = in[0]; out[w++] = in[1];
    for (size_t i = 0, zeros = 0; i < kept; i++) {
      if (zeros >= 2 && keep[i] <= 3) { out[w++] = 3; zeros = 0; }
      out[w++] = keep[i];
      zeros = keep[i] ? 0 : zeros + 1;
    }
  }
  free(raw); free(keep);
  return w;
as_it_is:
  free(raw); free(keep);
  memcpy(out, in, n);
  return n;
}

size_t nal_make(FilmNal *f, const uint8_t *in, size_t n, int key, const uint8_t **out) {
  const uint8_t *end = in + n, *p = in, *nal;
  const int first = f->hevc ? 35 : 9, set = f->hevc ? 33 : 7;     // the mark between pictures; settings
  size_t k, w = 0, units = 0;
  int own = 0, pictures = 0;
  while ((k = unit(f, &p, end, &nal))) { units++; if (type(f, nal) == set) own = 1; }
  // Every length becomes a start code of four; settings in front; rewritten data is smaller.
  const size_t need = n + 4 * units + f->nSets + 64;
  if (f->room < need) {
    uint8_t *more = realloc(f->buf, need * 3 / 2);
    if (!more) return 0;
    f->buf = more; f->room = need * 3 / 2;
  }
  int due = key && !own;
  for (p = in; (k = unit(f, &p, end, &nal)); ) {
    const int t = type(f, nal);
    if (due && t != first) { memcpy(f->buf + w, f->sets, f->nSets); w += f->nSets; due = 0; }
    if (f->hevc && (t == 63 || (nal[0] & 1) || nal[1] >> 3)) continue;      // the second layer
    memcpy(f->buf + w, START, 4);
    if (f->hevc && t == 62) {
      f->data++;
      if (f->toOne) {
        const int made = k <= RPU_MAX ? rpu_to_81(nal, (int)k, f->buf + w + 4, (int)(f->room - w - 4 < RPU_MAX ? f->room - w - 4 : RPU_MAX)) : 0;
        if (made) w += 4 + (size_t)made; else f->refused++;
        continue;
      }
    }
    if (f->hevc && t == 39) {
      const size_t made = withoutHdr10plus(nal, k, f->buf + w + 4);
      if (made) w += 4 + made;
      continue;
    }
    if (f->hevc ? t < 32 : t >= 1 && t <= 5) pictures++;
    memcpy(f->buf + w + 4, nal, k);
    w += 4 + k;
  }
  *out = f->buf;
  return pictures ? w : 0;
}
