// See film_mkv.h.
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "film_mkv.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define HEAD_BYTES (512L * 1024)       // the first piece asked for; the tracks are in it
#define HEAD_MAX   (32L * 1024 * 1024)
#define PIECE_MAX  (24L * 1024 * 1024) // a picture bigger than this is damage
#define FAR        (6L * 1024 * 1024)  // skipping more than this is faster with a new request

enum {
  ID_EBML = 0x1A45DFA3, ID_SEGMENT = 0x18538067, ID_SEEKHEAD = 0x114D9B74, ID_SEEK = 0x4DBB,
  ID_SEEKID = 0x53AB, ID_SEEKPOS = 0x53AC, ID_INFO = 0x1549A966, ID_SCALE = 0x2AD7B1,
  ID_DURATION = 0x4489, ID_TRACKS = 0x1654AE6B, ID_ENTRY = 0xAE, ID_NUMBER = 0xD7, ID_TYPE = 0x83,
  ID_DEFAULT = 0x88, ID_FORCED = 0x55AA, ID_ORIGINAL = 0x55AE, ID_COMMENTARY = 0x55AF,
  ID_EVERY = 0x23E383, ID_NAME = 0x536E, ID_LANG = 0x22B59C, ID_LANG2 = 0x22B59D, ID_CODEC = 0x86,
  ID_PRIV = 0x63A2, ID_DELAY = 0x56AA, ID_VIDEO = 0xE0, ID_WIDTH = 0xB0, ID_HEIGHT = 0xBA, ID_COLOUR = 0x55B0,
  ID_TRANSFER = 0x55BA, ID_AUDIO = 0xE1, ID_RATE = 0xB5, ID_CHANNELS = 0x9F, ID_BITS = 0x6264,
  ID_ADDMAP = 0x41E4, ID_ADDTYPE = 0x41E7, ID_ADDDATA = 0x41ED, ID_ENCODINGS = 0x6D80,
  ID_ENCODING = 0x6240, ID_COMPRESSION = 0x5034, ID_ALGO = 0x4254, ID_SETTINGS = 0x4255,
  ID_ENCRYPTION = 0x5035, ID_CUES = 0x1C53BB6B, ID_POINT = 0xBB, ID_CUETIME = 0xB3,
  ID_CUEPOSITIONS = 0xB7, ID_CUETRACK = 0xF7, ID_CUECLUSTER = 0xF1, ID_CLUSTER = 0x1F43B675,
  ID_TIME = 0xE7, ID_SIMPLE = 0xA3, ID_GROUP = 0xA0, ID_BLOCK = 0xA1, ID_REFERENCE = 0xFB,
};
#define UNKNOWN INT64_MAX              // an element that goes on until something else comes

// --- elements in memory --------------------------------------------------------------------

typedef struct { const uint8_t *p, *end; } Span;
typedef struct { uint32_t id; Span in; } El;

// A number with its length in front: the first bit that is set tells it. Returns its bytes,
// 0 when `n` is not enough.
static int vint(const uint8_t *p, size_t n, int keep, uint64_t *v) {
  int len = 1;
  if (!n || !p[0]) return 0;
  while (!(p[0] & (0x80 >> (len - 1)))) len++;
  if ((size_t)len > n) return 0;
  uint64_t r = keep ? p[0] : p[0] & (0x7f >> (len - 1)), ones = p[0] & (0x7f >> (len - 1));
  int all = ones == (uint64_t)(0x7f >> (len - 1));
  for (int i = 1; i < len; i++) { r = r << 8 | p[i]; if (p[i] != 0xff) all = 0; }
  *v = !keep && all ? (uint64_t)UNKNOWN : r;
  return len;
}
static int next(Span *s, El *e) {
  uint64_t id, size;
  const size_t n = (size_t)(s->end - s->p);
  const int a = vint(s->p, n, 1, &id);
  if (!a || a > 4) return 0;
  const int b = vint(s->p + a, n - (size_t)a, 0, &size);
  if (!b) return 0;
  const uint8_t *from = s->p + a + b;
  const size_t left = (size_t)(s->end - from);
  if (size > left) size = left;                       // cut short: what there is of it
  *e = (El){ (uint32_t)id, { from, from + size } };
  s->p = from + size;
  return 1;
}
static uint64_t num(Span s) {
  uint64_t v = 0;
  if (s.end - s.p > 8) return 0;
  while (s.p < s.end) v = v << 8 | *s.p++;
  return v;
}
static double real(Span s) {
  const uint64_t v = num(s);
  if (s.end - s.p == 4) { const uint32_t w = (uint32_t)v; float f; memcpy(&f, &w, 4); return f; }
  if (s.end - s.p == 8) { double d; memcpy(&d, &v, 8); return d; }
  return 0;
}
static void text(Span s, char *dst, size_t room) {
  size_t n = (size_t)(s.end - s.p);
  if (n >= room) n = room - 1;
  memcpy(dst, s.p, n); dst[n] = 0;
}

// --- the header ------------------------------------------------------------------------------

static void encodings(FilmTrack *t, Span in) {
  El e, c, x;
  while (next(&in, &e)) if (e.id == ID_ENCODING) while (next(&e.in, &c)) {
    if (c.id == ID_ENCRYPTION) t->packed = 1;
    if (c.id != ID_COMPRESSION) continue;
    uint64_t algo = 0;
    Span strip = { NULL, NULL };
    while (next(&c.in, &x)) {
      if (x.id == ID_ALGO) algo = num(x.in);
      if (x.id == ID_SETTINGS) strip = x.in;
    }
    if (algo != 3 || strip.end - strip.p > (long)sizeof t->strip) t->packed = 1;
    else if (strip.p) { t->nStrip = (int)(strip.end - strip.p); memcpy(t->strip, strip.p, (size_t)t->nStrip); }
  }
}
// "dvcC"/"dvvC": two bytes of version, profile (7 bits), level (6), then a bit each for the
// data, the second layer and the first, and what the first one is on its own (4).
static void dolby(FilmTrack *t, Span in) {
  El e;
  uint64_t type = 0;
  Span d = { NULL, NULL };
  while (next(&in, &e)) { if (e.id == ID_ADDTYPE) type = num(e.in); if (e.id == ID_ADDDATA) d = e.in; }
  if ((type != 0x64766343 && type != 0x64767643 && type != 0x64767743) || d.end - d.p < 5) return;
  t->dvProfile = d.p[2] >> 1;
  t->dvLevel   = (d.p[2] & 1) << 5 | d.p[3] >> 3;
  t->dvSecond  = d.p[3] >> 1 & 1;
  t->dvBase    = d.p[3] & 1;
  t->dvCompat  = d.p[4] >> 4;
}
static void track(FilmMkv *m, Span in) {
  FilmTrack t = { .isDefault = 1 };
  El e, x, y;
  if (m->n >= FILM_TRACKS) return;
  snprintf(t.lang, sizeof t.lang, "eng");             // what leaving it out means
  while (next(&in, &e)) switch (e.id) {
    case ID_NUMBER: t.number = (int)num(e.in); break;
    case ID_TYPE: t.kind = (int)num(e.in); break;
    case ID_DEFAULT: t.isDefault = (int)num(e.in); break;
    case ID_FORCED: t.forced = (int)num(e.in); break;
    case ID_ORIGINAL: t.original = (int)num(e.in); break;
    case ID_COMMENTARY: t.commentary = (int)num(e.in); break;
    case ID_EVERY: t.everyNs = (int64_t)num(e.in); break;
    case ID_DELAY: t.delayNs = (int64_t)num(e.in); break;
    case ID_NAME: text(e.in, t.name, sizeof t.name); break;
    case ID_LANG: text(e.in, t.lang, sizeof t.lang); break;
    case ID_CODEC: text(e.in, t.codec, sizeof t.codec); break;
    case ID_PRIV:
      free(t.priv);
      t.nPriv = (int)(e.in.end - e.in.p);
      if ((t.priv = malloc((size_t)t.nPriv + 1))) memcpy(t.priv, e.in.p, (size_t)t.nPriv); else t.nPriv = 0;
      break;
    case ID_VIDEO:
      while (next(&e.in, &x)) {
        if (x.id == ID_WIDTH) t.width = (int)num(x.in);
        if (x.id == ID_HEIGHT) t.height = (int)num(x.in);
        if (x.id == ID_COLOUR) while (next(&x.in, &y)) if (y.id == ID_TRANSFER) t.transfer = (int)num(y.in);
      }
      break;
    case ID_AUDIO:
      t.channels = 1; t.rate = 8000;
      while (next(&e.in, &x)) {
        if (x.id == ID_RATE) t.rate = (int)(real(x.in) + 0.5);
        if (x.id == ID_CHANNELS) t.channels = (int)num(x.in);
        if (x.id == ID_BITS) t.bits = (int)num(x.in);
      }
      break;
    case ID_ADDMAP: dolby(&t, e.in); break;
    case ID_ENCODINGS: encodings(&t, e.in); break;
    default: break;
  }
  m->t[m->n++] = t;
}
static void seekhead(FilmMkv *m, Span in) {
  El e, x;
  while (next(&in, &e)) if (e.id == ID_SEEK) {
    uint64_t id = 0, pos = 0;
    while (next(&e.in, &x)) { if (x.id == ID_SEEKID) id = num(x.in); if (x.id == ID_SEEKPOS) pos = num(x.in); }
    if (!pos) continue;
    if (id == ID_CUES) m->cues = m->body + (int64_t)pos;
    if (id == ID_INFO) m->info = m->body + (int64_t)pos;
    if (id == ID_TRACKS) m->tracks = m->body + (int64_t)pos;
  }
}
static void info(FilmMkv *m, Span in) {
  El e;
  double dur = 0;
  while (next(&in, &e)) {
    if (e.id == ID_SCALE && num(e.in)) m->scale = (int64_t)num(e.in);
    if (e.id == ID_DURATION) dur = real(e.in);
  }
  m->durNs = (int64_t)(dur * (double)m->scale);
}
static int byTime(const void *a, const void *b) {
  const FilmCue *x = a, *y = b;
  return x->ns < y->ns ? -1 : x->ns > y->ns;
}
static void cues(FilmMkv *m, Span in, int video) {
  El e, x, y;
  int room = 0;
  while (next(&in, &e)) if (e.id == ID_POINT) {
    int64_t t = -1, pos = -1;
    while (next(&e.in, &x)) {
      if (x.id == ID_CUETIME) t = (int64_t)num(x.in);
      if (x.id == ID_CUEPOSITIONS) {
        int number = 0;
        int64_t p = -1;
        while (next(&x.in, &y)) { if (y.id == ID_CUETRACK) number = (int)num(y.in); if (y.id == ID_CUECLUSTER) p = (int64_t)num(y.in); }
        if (number == video) pos = p;
      }
    }
    if (t < 0 || pos < 0) continue;
    if (m->nCues == room) {
      FilmCue *more = realloc(m->cue, (size_t)(room = room ? 2 * room : 1024) * sizeof *more);
      if (!more) return;
      m->cue = more;
    }
    m->cue[m->nCues++] = (FilmCue){ t * m->scale, m->body + pos };
  }
  if (m->nCues) qsort(m->cue, (size_t)m->nCues, sizeof *m->cue, byTime);
}

// --- reading it from the source ----------------------------------------------------------------

typedef struct { FilmMkv *m; int (*stop)(void *); void *u; char *why; size_t room; } Opening;

static int fail(Opening *o, const char *why) { snprintf(o->why, o->room, "%s", why); return 0; }

// Bytes at..at+n into a new buffer, waiting for them. Fewer when the file ends first.
static uint8_t *fetch(Opening *o, int64_t at, int64_t *n) {
  FilmSrc *s = o->m->src;
  uint8_t *b = malloc((size_t)*n + 1);
  if (!b) { fail(o, "no memory"); return NULL; }
  src_from(s, at, at + *n);
  int64_t got = 0;
  while (got < *n) {
    if (o->stop && o->stop(o->u)) { fail(o, "stopped"); free(b); return NULL; }
    int64_t k = src_ahead(s, at + got);
    if (k > *n - got) k = *n - got;
    if (k > 0 && src_copy(s, at + got, b + got, (size_t)k) == 1) { got += k; src_let_go(s, at + got); continue; }
    if (src_failed(s)) {
      char why[64];
      snprintf(why, sizeof why, "the source failed (%d)", src_failed(s));
      fail(o, why); free(b);
      return NULL;
    }
    if (src_total(s) >= 0 && at + got >= src_total(s)) break;
    src_wait(s, 100);
  }
  *n = got;
  return b;
}
// The element at `at`, whole. `in` points into the buffer returned.
static uint8_t *element(Opening *o, int64_t at, uint32_t id, Span *in) {
  int64_t n = HEAD_BYTES;
  uint8_t *b = fetch(o, at, &n);
  uint64_t eid, size;
  if (!b) return NULL;
  int a = vint(b, (size_t)n, 1, &eid), c = a ? vint(b + a, (size_t)(n - a), 0, &size) : 0;
  if (!c || eid != id || size > HEAD_MAX) { fail(o, "the index is not where the file says"); free(b); return NULL; }
  const int64_t whole = a + c + (int64_t)size;
  if (whole > n) {
    int64_t rest = whole - n;
    const int64_t had = n;
    uint8_t *more = fetch(o, at + n, &rest), *both = more ? realloc(b, (size_t)(had + rest) + 1) : NULL;
    if (!both) { free(more); free(b); return NULL; }
    memcpy(both + had, more, (size_t)rest);
    free(more);
    b = both; n = had + rest;
  }
  *in = (Span){ b + a + c, b + (whole < n ? whole : n) };
  return b;
}

int fm_open(FilmMkv *m, FilmSrc *src, int (*stop)(void *), void *u, char *why, size_t room) {
  Opening o = { m, stop, u, why, room };
  int64_t n = HEAD_BYTES;
  int haveInfo = 0;
  El e;
  Span in;
  memset(m, 0, sizeof *m);
  m->src = src; m->scale = 1000000; m->clusterMs = 0;
  why[0] = 0;
  uint8_t *b = fetch(&o, 0, &n);
  if (!b) return 0;
  Span file = { b, b + n };
  if (!next(&file, &e) || e.id != ID_EBML) { free(b); return fail(&o, "not an MKV"); }
  uint64_t id, size;
  const int a = vint(file.p, (size_t)(file.end - file.p), 1, &id);
  const int c = a && id == ID_SEGMENT ? vint(file.p + a, (size_t)(file.end - file.p - a), 0, &size) : 0;
  if (!c) { free(b); return fail(&o, "not an MKV"); }
  m->body = file.p + a + c - b;
  // One element after the other, as long as they are whole in this first piece. What comes
  // later (tracks behind big attachments) is found through the list of places.
  for (int64_t at = m->body; at < n; ) {
    const uint8_t *p = b + at;
    const int x = vint(p, (size_t)(n - at), 1, &id), y = x ? vint(p + x, (size_t)(n - at - x), 0, &size) : 0;
    if (!y) break;
    if (id == ID_CLUSTER) { m->first = at; break; }
    if (id == ID_TRACKS) m->tracks = at;
    if (id == ID_INFO) m->info = at;
    if (id == ID_CUES) m->cues = at;
    if (size > (uint64_t)(n - at - x - y)) break;
    in = (Span){ p + x + y, p + x + y + size };
    if (id == ID_SEEKHEAD) seekhead(m, in);
    if (id == ID_INFO) { info(m, in); haveInfo = 1; }
    if (id == ID_TRACKS && !m->n) while (next(&in, &e)) if (e.id == ID_ENTRY) track(m, e.in);
    at += x + y + (int64_t)size;
  }
  free(b);
  if (!haveInfo && m->info) {
    if (!(b = element(&o, m->info, ID_INFO, &in))) return 0;
    info(m, in); free(b);
  }
  if (!m->n && m->tracks) {
    if (!(b = element(&o, m->tracks, ID_TRACKS, &in))) return 0;
    while (next(&in, &e)) if (e.id == ID_ENTRY) track(m, e.in);
    free(b);
  }
  int video = 0;
  for (int i = 0; i < m->n && !video; i++) if (m->t[i].kind == FT_VIDEO) video = m->t[i].number;
  if (!video) return fail(&o, "no picture in it");
  if (!m->cues) return fail(&o, "no list of keyframes");
  if (!(b = element(&o, m->cues, ID_CUES, &in))) return 0;
  cues(m, in, video);
  free(b);
  if (!m->nCues) return fail(&o, "an empty list of keyframes");
  m->want = ~0ull;
  return 1;
}
void fm_close(FilmMkv *m) {
  for (int i = 0; i < m->n; i++) free(m->t[i].priv);
  free(m->cue); free(m->buf);
  memset(m, 0, sizeof *m);
}

// --- going through it --------------------------------------------------------------------------

void fm_want(FilmMkv *m, uint64_t tracks) { m->want = tracks; }

int64_t fm_seek(FilmMkv *m, int64_t ns) {
  int lo = 0, hi = m->nCues - 1;
  while (lo < hi) {
    const int mid = (lo + hi + 1) / 2;
    if (m->cue[mid].ns <= ns) lo = mid; else hi = mid - 1;
  }
  m->at = m->cue[lo].pos;
  m->laced = m->laces = 0;
  src_from(m->src, m->at, 0);
  return m->cue[lo].ns;
}

static int index_(const FilmMkv *m, int number) {
  for (int i = 0; i < m->n; i++) if (m->t[i].number == number) return i;
  return -1;
}

// A block: track, time, flags, then one frame or several laced together. Notes where they
// are in m->buf, each with the bytes in front that the file leaves out.
static void block(FilmMkv *m, size_t from, size_t len, int key) {
  const uint8_t *p = m->buf + from, *end = p + len;
  uint64_t number;
  const int a = vint(p, len, 0, &number);
  m->laces = m->laced = 0;
  if (!a || len < (size_t)a + 3) return;
  const int i = index_(m, (int)number);
  if (i < 0 || i > 63 || !(m->want >> i & 1)) return;
  const FilmTrack *t = &m->t[i];
  const int16_t rel = (int16_t)(p[a] << 8 | p[a + 1]);
  const int flags = p[a + 2], how = flags >> 1 & 3;
  size_t size[256];
  int n = 1;
  p += a + 3;
  if (how) {
    if (p >= end) return;
    n = *p++ + 1;
    size_t sum = 0;
    if (how == 1) for (int k = 0; k < n - 1; k++) {           // Xiph: 255, 255, ..., the rest
      size[k] = 0;
      do { if (p >= end) return; size[k] += *p; } while (*p++ == 255);
      sum += size[k];
    } else if (how == 3) {                                    // EBML: the first, then differences
      uint64_t v;
      for (int k = 0; k < n - 1; k++) {
        const int b = vint(p, (size_t)(end - p), 0, &v);
        if (!b) return;
        p += b;
        size[k] = k ? size[k - 1] + (size_t)((int64_t)v - ((1ll << (7 * b - 1)) - 1)) : (size_t)v;
        if (size[k] > len) return;
        sum += size[k];
      }
    } else {
      for (int k = 0; k < n - 1; k++) { size[k] = (size_t)(end - p) / (size_t)n; sum += size[k]; }
    }
    if (sum > (size_t)(end - p)) return;
    size[n - 1] = (size_t)(end - p) - sum;
  } else size[0] = (size_t)(end - p);
  const int64_t ns = (m->clusterMs + rel) * m->scale - t->delayNs;
  size_t at = (size_t)(p - m->buf);
  for (int k = 0; k < n; k++) {
    m->lace[k].ns = ns + k * t->everyNs;
    m->lace[k].from = at; m->lace[k].len = size[k];
    at += size[k];
  }
  m->laces = n; m->laceTrack = i;
  m->laceKey = key >= 0 ? key : flags >> 7;
}

static int give(FilmMkv *m, FilmPiece *p) {
  const FilmTrack *t = &m->t[m->laceTrack];
  const int k = m->laced++;
  size_t from = m->lace[k].from, n = m->lace[k].len;
  if (t->nStrip) {      // there is room: the block's own head is at least four bytes, see below
    from -= (size_t)t->nStrip; n += (size_t)t->nStrip;
    memcpy(m->buf + from, t->strip, (size_t)t->nStrip);       // over the frame before, already used
  }
  *p = (FilmPiece){ m->laceTrack, m->lace[k].ns, m->laceKey, m->buf + from, n };
  return 1;
}

int fm_next(FilmMkv *m, FilmPiece *p) {
  while (1) {
    if (m->laced < m->laces) return give(m, p);
    uint8_t h[12];
    uint64_t id, size;
    int got = 12, r;
    while ((r = src_copy(m->src, m->at, h, (size_t)got)) < 0 && got > 2) got--;     // the last bytes of the file
    if (r < 0) return src_failed(m->src) ? -2 : -1;
    if (!r) return 0;
    const int a = vint(h, (size_t)got, 1, &id), b = a ? vint(h + a, (size_t)(got - a), 0, &size) : 0;
    if (!b || a > 4) {                                        // lost: on to the next cluster
      m->at++;
      src_let_go(m->src, m->at);
      continue;
    }
    const int64_t in = m->at + a + b;
    if (id == ID_CLUSTER || id == ID_SEGMENT) { m->at = in; src_let_go(m->src, in); continue; }
    if (id == ID_TIME && size <= 8) {
      if ((r = src_copy(m->src, in, h, (size_t)size)) <= 0) return r ? -1 : 0;
      m->clusterMs = (int64_t)num((Span){ h, h + size });
    } else if (id == ID_SIMPLE || id == ID_GROUP) {
      if (size > PIECE_MAX) { m->at++; continue; }
      const size_t front = sizeof m->t[0].strip;              // room for bytes the file leaves out
      if (m->room < size + front) {
        uint8_t *more = realloc(m->buf, (size_t)size * 3 / 2 + front);
        if (!more) return -2;
        m->buf = more; m->room = (size_t)size * 3 / 2 + front;
      }
      if ((r = src_copy(m->src, in, m->buf + front, (size_t)size)) <= 0) return r ? src_failed(m->src) ? -2 : -1 : 0;
      if (id == ID_SIMPLE) block(m, front, (size_t)size, -1);
      else {
        Span g = { m->buf + front, m->buf + front + size }, b2 = { NULL, NULL };
        El e;
        int key = 1;
        while (next(&g, &e)) { if (e.id == ID_BLOCK) b2 = e.in; if (e.id == ID_REFERENCE) key = 0; }
        if (b2.p) block(m, (size_t)(b2.p - m->buf), (size_t)(b2.end - b2.p), key);
      }
    }
    if (size >= (uint64_t)UNKNOWN) { m->at = in; continue; }
    m->at = in + (int64_t)size;
    if (size > (uint64_t)FAR && src_ahead(m->src, in) < (int64_t)size) src_from(m->src, m->at, 0);
    else src_let_go(m->src, m->at);
  }
}
