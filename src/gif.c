// Animated GIF of the collection covers (#29) and profile photos (#45).
// See gif.h for where it animates and why.
#include "gif.h"
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

// ---------------------------------------------------------------- structure
//
// WALKS THE FILE WITHOUT DECODING ANY PIXEL. Every GIF block is prefixed by
// its size, so each frame can be found by skipping the compressed data
// without touching the LZW. This serves two questions:
//   - "is this an animation or a still image?" (gif_animated)
//   - "where does each frame start and end?"   (gif_map, which the decoder uses)
//
// There is no size limit here on purpose: the function reads the whole file
// once, when the panel opens, and the largest cover GIF measured is ~1 MB. If
// that ever changes, the ceiling goes in the caller.

// Skips a chain of sub-blocks: each begins with its own size, and the chain
// ends at a zero size. Returns the position after the terminator, or 0 when
// the file ends midway (a truncated file does not become an infinite loop).
static size_t skipSubBlocks(const unsigned char *b, size_t n, size_t p) {
  while (p < n) {
    size_t len = b[p++];
    if (!len) return p;
    if (p + len > n) return 0;
    p += len;
  }
  return 0;
}

// Header + logical screen descriptor + global palette, in bytes. 0 if the
// file is not even a GIF.
static size_t headerN(const unsigned char *b, size_t n) {
  size_t p;
  if (n < 14 || memcmp(b, "GIF8", 4)) return 0;
  // 6 for the signature + 7 for the screen descriptor; bit 7 of the descriptor's
  // fifth byte says whether there is a global palette, which takes 3 * 2^(N+1)
  // bytes after it.
  p = 13;
  if (b[10] & 0x80) p += (size_t)3 << ((b[10] & 7) + 1);
  return p <= n ? p : 0;
}

// Reads the whole file. Returns NULL (and leaves no garbage) on any failure.
static unsigned char *readAll(const char *path_str, size_t *n) {
  FILE *f;
  long size;
  unsigned char *b;
  size_t reads;
  *n = 0;
  if (!path_str || !path_str[0]) return NULL;
  f = fopen(path_str, "rb");
  if (!f) return NULL;
  fseek(f, 0, SEEK_END);
  size = ftell(f);
  rewind(f);
  if (size < 14) { fclose(f); return NULL; }
  b = (unsigned char *)malloc((size_t)size);
  if (!b) { fclose(f); return NULL; }
  reads = fread(b, 1, (size_t)size, f);
  fclose(f);
  if (reads != (size_t)size) { free(b); return NULL; }
  *n = reads;
  return b;
}

// ---------------------------------------------------------------- budget
//
// WHY THERE IS ONE (24/09/2026). Records 2340/2341/2351 (Tizen 6,
// deviceMemory 1): each avatar GIF that started animating cost a 2.3 s frame
// (`des=2353`, `des=2342`, `des=2387`) and the Worker could not keep up with
// the pace ("went around the 35 frames in 4119 ms", for a 1050 ms GIF). On a
// TV that already spends seconds idle with the home alone (`swap=` of 3 to 6 s
// with no GIF at all), animation is work it has nowhere to take from. It is
// not proven that the GIF brought the page down: all three sessions died on
// the home, 150 to 420 s after the last GIF. What is measured is the cost
// above.
//
// THE MEASURE IS WHAT THE GIF DECODES PER LAP, frames x logical screen x 4. It
// is not retained memory (the decoder keeps one composed frame at a time, see
// "decoder" below), it is the decode work per lap. The table stayed as it was
// in 1.4.6 when decoding became native (1.4.7): the per-frame cost dropped,
// but there is no measurement on a 2 GB TV that justifies touching it.
//
//   RAM <= 1 GB       0   does not animate: first frame stays, still
//   1 GB < RAM < 4   48 MB  35x512x512 (37 MB) and 51x360x360 (26 MB) animate;
//                          75x500x375 (56 MB) stays still
//   RAM >= 4 GB     no ceiling (as it always was)
//   no deviceMemory 48 MB  A Chromium that does not report is the oldest
//
// The 48 MB is a GUESS from the records' GIFs, not a measured limit: no 2 GB
// device here. The collection GIFs seen (21x498x448 = 19 MB,
// 45x480x270 = 23 MB) keep animating on 2 GB.
size_t gif_cost(int frames, int screenW, int screenH) {
  if (frames < 1 || screenW < 1 || screenH < 1) return 0;
  return (size_t)frames * (size_t)screenW * (size_t)screenH * 4u;
}

size_t gif_budget_to(double memGB) {
  if (memGB <= 0.0) return (size_t)48 * 1024 * 1024;
  if (memGB <= 1.0) return 0;
  if (memGB < 4.0) return (size_t)48 * 1024 * 1024;
  return GIF_NO_CEILING;
}

#ifdef __EMSCRIPTEN__
EM_JS(double, gif_js_memory_gb, (), {
  try {
    var m = (typeof navigator !== 'undefined') ? navigator.deviceMemory : 0;
    return (typeof m === 'number' && m > 0) ? m : 0;
  } catch (e) { return 0; }
});

// Decided once: RAM does not change while the app is open.
static size_t budget(void) {
  static int was_read;
  static size_t orc;
  if (!was_read) {
    double gb = gif_js_memory_gb();
    was_read = 1;
    orc = gif_budget_to(gb);
    if (orc == GIF_NO_CEILING)
      printf("[gif] animation budget: no cap (deviceMemory=%g GB)\n", gb);
    else if (!orc)
      printf("[gif] animation budget: none (deviceMemory=%g GB): GIF stays on the first frame\n", gb);
    else
      printf("[gif] animation budget: %u MB per GIF (deviceMemory=%g GB)\n",
             (unsigned)(orc / (1024 * 1024)), gb);
    fflush(stdout);
  }
  return orc;
}

int gif_can_animate(void) { return budget() != 0; }
#else
int gif_can_animate(void) { return 0; }
#endif

int gif_map(const unsigned char *b, size_t n, GifFrame *q, int max) {
  size_t p, gce = 0, gceN = 0;
  int found = 0;
  if (!b || !q || max < 1) return 0;
  p = headerN(b, n);
  if (!p) return 0;

  while (p < n && found < max) {
    unsigned char sep = b[p];
    if (sep == 0x3B) break;                       // fim do arquivo
    if (sep == 0x21) {                            // extensao: rotulo + blocos
      size_t ini = p, endExt;
      if (p + 2 > n) break;
      endExt = skipSubBlocks(b, n, p + 2);
      if (!endExt) break;
      // THE GRAPHIC CONTROL APPLIES TO THE NEXT FRAME, and it is where the
      // delay and the disposal method come from. Kept whole (and not just
      // interpreted) because the decoder reads the transparent color from it.
      if (b[p + 1] == 0xF9) { gce = ini; gceN = endExt - ini; }
      p = endExt;
      continue;
    }
    if (sep != 0x2C) break;                       // byte inesperado: desiste
    if (p + 10 > n) break;                        // separador + 9 do descritor
    {
      GifFrame *d = &q[found];
      unsigned char fields = b[p + 9];
      size_t data = p + 10;
      d->left  = b[p + 1] | (b[p + 2] << 8);
      d->top = b[p + 3] | (b[p + 4] << 8);
      d->larg = b[p + 5] | (b[p + 6] << 8);
      d->alt  = b[p + 7] | (b[p + 8] << 8);
      if (fields & 0x80) data += (size_t)3 << ((fields & 7) + 1);  // paleta local
      if (data >= n) break;
      data = skipSubBlocks(b, n, data + 1);    // +1: tamanho minimo do codigo
      if (!data) break;                          // chain did not close: not a frame
      d->ini = p; d->end_pos = data;
      d->gce = gce; d->gceN = gceN;
      d->lag = 100;
      d->discard = 0;
      if (gceN >= 6) {
        d->discard = (b[gce + 3] >> 2) & 7;
        d->lag = (b[gce + 4] | (b[gce + 5] << 8)) * 10;
        // A DELAY OF 0 OR 1 HUNDREDTH BECOMES 100 ms. It is what every browser does
        // with old GIFs that recorded 0; without this a "0 ms" GIF would try
        // to switch frames on every pass of the loop.
        if (d->lag < 20) d->lag = 100;
      }
      gce = 0; gceN = 0;
      found++;
      p = data;
    }
  }
  return found;
}

int gif_animated(const char *path_str) {
  GifFrame q[2];
  size_t n = 0;
  unsigned char *b = readAll(path_str, &n);
  int r;
  if (!b) return 0;
  // TWO ALREADY ANSWER THE QUESTION. Scanning a two-hundred-frame GIF to the
  // end just to say "yes" would be wasted work.
  r = gif_map(b, n, q, 2) > 1;
  free(b);
  return r;
}


// ---------------------------------------------------------------- decoder
//
// WHY NATIVE (#84, 1.4.7). Up to 1.4.6 each frame was reassembled as a
// single-frame GIF and handed to the BROWSER to decode (Worker with
// createImageBitmap, or <img>): copy to the Worker, asynchronous decode,
// compositing and reduction on the OffscreenCanvas, ImageBitmap back to the
// main thread, its texImage2D. On rawldon's AU7000 (Tizen 6, 2 GB), from
// 1.4.1 to 1.4.6: "went around the 198 frames in 27604 ms", ~7 frames per
// second.
//
// WHAT IS MEASURED AND WHAT IS NOT (tests/gifbanco-tizen.sh, Mac's Chrome,
// GIFs of 35x512x512, 75x500x375 and 198x250x250):
//   - with the caller's 67 ms step, 1.4.6 went around in 2.9 s, 6.2 s and
//     16.2 s for a nominal 1.05 s, 3 s and 9.9 s. The step pinned the GIF to
//     15 fps and still lost phase at each switch.
//   - without the step, the same 1.4.6 keeps up with the nominal ON THE MAC:
//     the Worker delivers a frame in 0.6 to 2 ms. This file's decode (wasm)
//     takes 0.9 to 3.8 ms. That is: on the Mac the browser is no slower than
//     this.
//   - ON THE TV it is not known which piece of the round trip costs the ~140
//     ms per frame (Chromium 76: OffscreenCanvas, ImageBitmap to WebGL,
//     postMessage with the main thread busy). The native path takes ALL of
//     them out of the way, and the remaining cost is pure CPU, predictable
//     and measured here per frame (the "decode X ms por quadro" log).
//
// HERE THE WHOLE GIF IS C: LZW, palette, transparency, interlacing, disposal
// and the reduction to the card size, on a pthread (gif_fio_*). The main
// thread only does glTexSubImage2D of the ROWS THAT CHANGED. The browser does
// not come into it.
//
// Written here, and not imported: it is a few hundred lines on top of the
// gif_map that already existed, and the format is closed (GIF89a,
// CompuServe 1990). No third-party code, no new license.
//
// MEMORY: one composed frame at a time (logical screen x 4), plus the copy of
// the area that disposal 3 restores (only if some frame uses it), plus the
// reduced output. The frames stay compressed in the file itself, which stays
// in memory.

typedef struct {
  const unsigned char *b;
  size_t n, p;            // end of the frame's range; next byte
  unsigned sub;           // bytes remaining in the current sub-block
  int end_pos;                // the chain ended (terminator or end of the range)
  uint32_t bits;
  int nbits;
} Reader;

struct GifDec {
  unsigned char *b;
  size_t n;
  GifFrame *q;
  int nq, screenW, screenH, outW, outH;
  int next;               // proximo quadro a decodificar
  int prev;           // ultimo quadro desenhado (-1 = nenhum)
  uint32_t *screen;         // RGBA composto, screenW*screenH
  uint32_t *saved;        // copy for disposal 3, screenW*screenH (or NULL)
  unsigned char *idx;     // indices of one frame, larg*alt
  size_t idxCap;
  uint32_t *out2;        // RGBA reduzido, outW*outH
  int *colX, *linY;       // where each output column/row starts on the screen
  // LZW table: 4096 codes of up to 12 bits (see lzw()).
  uint32_t pos[4096];
  uint16_t compr[4096];
};

static int readByte(Reader *l) {
  if (l->end_pos) return -1;
  while (!l->sub) {
    if (l->p >= l->n) { l->end_pos = 1; return -1; }
    l->sub = l->b[l->p++];
    if (!l->sub) { l->end_pos = 1; return -1; }
  }
  if (l->p >= l->n) { l->end_pos = 1; return -1; }
  l->sub--;
  return l->b[l->p++];
}

// GIF LZW: variable-width codes (minimum+1 up to 12 bits), least significant
// bit first, with CLEAR and END. Writes up to `total` indices into `dst` and
// returns how many it wrote. A code outside the table (corrupt file) STOPS
// the frame there: the rest of it is not drawn, as in Chromium.
//
// THE TABLE KEEPS WHERE EACH STRING ALREADY IS IN THE OUTPUT, and not the
// prefix chain: every new entry is "the previous code's string + the first
// symbol of the current one", and that sequence was just written to `dst`
// starting where the previous one was written. Emitting a code becomes
// copying `compr` bytes from behind — as in LZ77 —, instead of walking the
// chain one byte at a time. In the KwKwK case (the requested code is the one
// being created) the copy overlaps the destination by one byte, and that is
// why it is done in order, byte by byte.
static size_t lzw(GifDec *d, Reader *l, int min, unsigned char *dst, size_t total) {
  int clear, eoi, next, larg, prev = -1;
  size_t pos = 0, posAnt = 0;
  uint32_t mask;
  if (min < 1 || min > 11) return 0;
  clear = 1 << min; eoi = clear + 1; next = eoi + 1; larg = min + 1;
  mask = (1u << larg) - 1;
  while (pos < total) {
    int cod;
    while (l->nbits < larg) {
      int c;
      if (l->sub && l->p < l->n) { l->sub--; c = l->b[l->p++]; }
      else if ((c = readByte(l)) < 0) return pos;
      l->bits |= (uint32_t)c << l->nbits;
      l->nbits += 8;
    }
    cod = (int)(l->bits & mask);
    l->bits >>= larg;
    l->nbits -= larg;
    if (cod < clear) {                        // root: a single symbol
      if (prev >= 0 && next < 4096) {
        d->pos[next] = (uint32_t)posAnt;
        d->compr[next] = (uint16_t)(d->compr[prev] + 1);
        if (++next == (1 << larg) && larg < 12) { larg++; mask = (1u << larg) - 1; }
      }
      d->compr[cod] = 1;
      posAnt = pos;
      dst[pos++] = (uint8_t)cod;
      prev = cod;
      continue;
    }
    if (cod == clear) {
      next = eoi + 1; larg = min + 1; mask = (1u << larg) - 1; prev = -1;
      continue;
    }
    if (cod == eoi || prev < 0 || cod > next || (cod == next && next >= 4096)) break;
    if (next < 4096) {
      d->pos[next] = (uint32_t)posAnt;
      d->compr[next] = (uint16_t)(d->compr[prev] + 1);
      if (++next == (1 << larg) && larg < 12) { larg++; mask = (1u << larg) - 1; }
    }
    { size_t n = d->compr[cod], of = d->pos[cod], k;
      if (n > total - pos) n = total - pos;
      if (of + n <= pos) memcpy(dst + pos, dst + of, n);
      else for (k = 0; k < n; k++) dst[pos + k] = dst[of + k];
      posAnt = pos;
      pos += n;
    }
    prev = cod;
  }
  return pos;
}

// Actual row of the n-th decoded row of an interlaced frame: passes of
// every 8 (starting at 0), every 8 (from 4), every 4 (from 2), every 2 (from 1).
static int lineInterlaced(int n, int alt) {
  int p1 = (alt + 7) / 8, p2 = (alt + 3) / 8, p3 = (alt + 1) / 4;
  if (n < p1) return n * 8;
  n -= p1;
  if (n < p2) return 4 + n * 8;
  n -= p2;
  if (n < p3) return 2 + n * 4;
  n -= p3;
  return 1 + n * 2;
}

static void clearArea(uint32_t *px, int W, int x0, int y0, int x1, int y1) {
  int y;
  for (y = y0; y < y1; y++) memset(px + (size_t)y * W + x0, 0, (size_t)(x1 - x0) * 4);
}
static void copyArea(uint32_t *dst, const uint32_t *src, int W, int x0, int y0, int x1, int y1) {
  int y;
  for (y = y0; y < y1; y++)
    memcpy(dst + (size_t)y * W + x0, src + (size_t)y * W + x0, (size_t)(x1 - x0) * 4);
}

// The frame's rectangle, clipped to the logical screen. 0 when nothing is left.
static int areaOf(const GifDec *d, const GifFrame *q, int *x0, int *y0, int *x1, int *y1) {
  *x0 = q->left < d->screenW ? q->left : d->screenW;
  *y0 = q->top < d->screenH ? q->top : d->screenH;
  *x1 = q->left + q->larg < d->screenW ? q->left + q->larg : d->screenW;
  *y1 = q->top + q->alt < d->screenH ? q->top + q->alt : d->screenH;
  return *x1 > *x0 && *y1 > *y0;
}

// BOX AVERAGE: each output pixel is the average of the screen pixels it
// covers. The color is the average of only the OPAQUE ones (in GIF the alpha
// is 0 or 255, and summing the black of the transparent ones would darken the
// edge); the alpha is the opaque fraction.
// Recomputes only the rectangle [ox0,ox1) x [oy0,oy1) of the output.
static void reduce(GifDec *d, int ox0, int oy0, int ox1, int oy1) {
  int ox, oy;
  if (d->outW == d->screenW && d->outH == d->screenH) {
    copyArea(d->out2, d->screen, d->screenW, ox0, oy0, ox1, oy1);
    return;
  }
  for (oy = oy0; oy < oy1; oy++) {
    int sy0 = d->linY[oy], sy1 = d->linY[oy + 1];
    uint32_t *o = d->out2 + (size_t)oy * d->outW;
    for (ox = ox0; ox < ox1; ox++) {
      int sx0 = d->colX[ox], sx1 = d->colX[ox + 1], sx, sy;
      unsigned r = 0, g = 0, bl = 0, cnt = 0, area = (unsigned)((sx1 - sx0) * (sy1 - sy0));
      for (sy = sy0; sy < sy1; sy++) {
        const uint32_t *s = d->screen + (size_t)sy * d->screenW;
        for (sx = sx0; sx < sx1; sx++) {
          uint32_t c = s[sx];
          if (c >> 24) { r += c & 0xFF; g += (c >> 8) & 0xFF; bl += (c >> 16) & 0xFF; cnt++; }
        }
      }
      if (!cnt) { o[ox] = 0; continue; }
      o[ox] = (r / cnt) | ((g / cnt) << 8) | ((bl / cnt) << 16) |
              ((cnt == area ? 255u : cnt * 255u / area) << 24);
    }
  }
}

void gif_size_out(int screenW, int screenH, int largTarget, int *outW, int *outH) {
  int w = largTarget, h;
  if (screenW < 1 || screenH < 1) { *outW = *outH = 0; return; }
  if (w < 1 || w > screenW) w = screenW;
  h = (int)((double)screenH * w / screenW + 0.5);
  if (h < 1) h = 1;
  if (h > screenH) h = screenH;
  *outW = w; *outH = h;
}

void gif_dec_close(GifDec *d) {
  if (!d) return;
  free(d->b); free(d->q); free(d->screen); free(d->saved); free(d->idx);
  free(d->out2); free(d->colX); free(d->linY);
  free(d);
}

// Ceiling of mapped frames. A GifFrame is ~70 bytes: 4096 is 280 KB, and only
// during opening (afterwards it shrinks to the ones that exist).
#define NV_GIF_MAX_Q 4096

GifDec *gif_dec_open(unsigned char *b, size_t n, int outW, int outH) {
  GifDec *d;
  GifFrame *q;
  int nq, screenW, screenH, i, needsSaved = 0;
  if (!b) return NULL;
  if (n < 14 || memcmp(b, "GIF8", 4)) { free(b); return NULL; }
  screenW = b[6] | (b[7] << 8);
  screenH = b[8] | (b[9] << 8);
  // THE SCREEN HAS A CEILING: the app runs with ABORTING_MALLOC on Tizen, and a
  // 65535x65535 header would ask for 17 GB. No cover or avatar comes close.
  if (screenW < 1 || screenH < 1 || (long)screenW * screenH > GIF_SCREEN_MAX ||
      outW < 1 || outH < 1 || outW > screenW || outH > screenH) { free(b); return NULL; }
  q = (GifFrame *)malloc(sizeof *q * NV_GIF_MAX_Q);
  if (!q) { free(b); return NULL; }
  nq = gif_map(b, n, q, NV_GIF_MAX_Q);
  if (nq < 2) { free(q); free(b); return NULL; }
  { GifFrame *smaller = (GifFrame *)realloc(q, sizeof *q * (size_t)nq); if (smaller) q = smaller; }
  d = (GifDec *)calloc(1, sizeof *d);
  if (!d) { free(q); free(b); return NULL; }
  d->b = b; d->n = n; d->q = q; d->nq = nq;
  d->screenW = screenW; d->screenH = screenH; d->outW = outW; d->outH = outH;
  d->prev = -1;
  for (i = 0; i < nq; i++) if (q[i].discard == 3) needsSaved = 1;
  d->screen = (uint32_t *)calloc((size_t)screenW * screenH, 4);
  d->saved = needsSaved ? (uint32_t *)calloc((size_t)screenW * screenH, 4) : NULL;
  d->out2 = (uint32_t *)calloc((size_t)outW * outH, 4);
  d->colX = (int *)malloc(sizeof(int) * (size_t)(outW + 1));
  d->linY = (int *)malloc(sizeof(int) * (size_t)(outH + 1));
  if (!d->screen || !d->out2 || !d->colX || !d->linY || (needsSaved && !d->saved)) {
    gif_dec_close(d);
    return NULL;
  }
  for (i = 0; i <= outW; i++) d->colX[i] = (int)((long)i * screenW / outW);
  for (i = 0; i <= outH; i++) d->linY[i] = (int)((long)i * screenH / outH);
  return d;
}

int gif_dec_frames(const GifDec *d) { return d ? d->nq : 0; }
void gif_dec_screen(const GifDec *d, int *w, int *h) { *w = d ? d->screenW : 0; *h = d ? d->screenH : 0; }
int gif_dec_delay(const GifDec *d, int i) { return d && i >= 0 && i < d->nq ? d->q[i].lag : 100; }
const unsigned char *gif_dec_out(const GifDec *d) { return d ? (const unsigned char *)d->out2 : NULL; }
const unsigned char *gif_dec_composite(const GifDec *d) { return d ? (const unsigned char *)d->screen : NULL; }

int gif_dec_next(GifDec *d, int *y0s, int *y1s) {
  const GifFrame *q;
  const unsigned char *b, *colors;
  size_t p, total, made_ones = 0;
  uint32_t pal[256];
  int i, k, palN = 0, transp = -1, entrel, larg, alt, fields;
  int x0, y0, x1, y1, dx0 = 0, dy0 = 0, dx1 = 0, dy1 = 0, has;
  if (!d || !y0s || !y1s) return -1;
  i = d->next;
  q = &d->q[i];
  b = d->b;
  has = areaOf(d, q, &x0, &y0, &x1, &y1);

  // WHAT CHANGES ON SCREEN: this frame's area plus what the previous frame's
  // disposal touches. Frame 0 (also on loop wraparound) starts from a clean screen.
  if (i == 0 || d->prev < 0) {
    memset(d->screen, 0, (size_t)d->screenW * d->screenH * 4);
    dx1 = d->screenW; dy1 = d->screenH;
  } else {
    const GifFrame *a = &d->q[d->prev];
    int ax0, ay0, ax1, ay1;
    if (has) { dx0 = x0; dy0 = y0; dx1 = x1; dy1 = y1; }
    if ((a->discard == 2 || (a->discard == 3 && d->saved)) &&
        areaOf(d, a, &ax0, &ay0, &ax1, &ay1)) {
      if (a->discard == 2) clearArea(d->screen, d->screenW, ax0, ay0, ax1, ay1);
      else copyArea(d->screen, d->saved, d->screenW, ax0, ay0, ax1, ay1);
      if (!has) { dx0 = ax0; dy0 = ay0; dx1 = ax1; dy1 = ay1; }
      else {
        if (ax0 < dx0) dx0 = ax0;
        if (ay0 < dy0) dy0 = ay0;
        if (ax1 > dx1) dx1 = ax1;
        if (ay1 > dy1) dy1 = ay1;
      }
    }
  }
  if (q->discard == 3 && d->saved && has) copyArea(d->saved, d->screen, d->screenW, x0, y0, x1, y1);

  // PALETTE: the frame's local one, otherwise the global. A file with none, or
  // an index beyond the palette, does not draw. gif_map already checked
  // that the local one fits.
  fields = b[q->ini + 9];
  entrel = (fields & 0x40) != 0;
  p = q->ini + 10;
  if (fields & 0x80) {
    palN = 1 << ((fields & 7) + 1);
    colors = b + p;
    p += (size_t)palN * 3;
  } else {
    if (b[10] & 0x80) palN = 1 << ((b[10] & 7) + 1);
    colors = b + 13;
  }
  for (k = 0; k < palN; k++)
    pal[k] = colors[k * 3] | ((uint32_t)colors[k * 3 + 1] << 8) |
             ((uint32_t)colors[k * 3 + 2] << 16) | 0xFF000000u;
  if (q->gceN >= 7 && (b[q->gce + 3] & 1)) transp = b[q->gce + 6];

  larg = q->larg; alt = q->alt;
  total = (size_t)larg * (size_t)alt;
  if (has && total && p < q->end_pos) {
    if (total > d->idxCap) {
      unsigned char *new_one = (unsigned char *)realloc(d->idx, total);
      if (new_one) { d->idx = new_one; d->idxCap = total; }
    }
    if (total <= d->idxCap) {
      Reader l;
      memset(&l, 0, sizeof l);
      l.b = b; l.n = q->end_pos; l.p = p + 1;
      made_ones = lzw(d, &l, b[p], d->idx, total);
    }
  }
  // Composes the rows the LZW delivered (the last one may come half-done).
  if (made_ones) {
    int n, lines = (int)((made_ones + (size_t)larg - 1) / (size_t)larg);
    for (n = 0; n < lines; n++) {
      int y = q->top + (entrel ? lineInterlaced(n, alt) : n), x, xmax = larg;
      const unsigned char *s = d->idx + (size_t)n * larg;
      uint32_t *o;
      if (y < y0 || y >= y1) continue;
      o = d->screen + (size_t)y * d->screenW;
      if ((size_t)(n + 1) * larg > made_ones) xmax = (int)(made_ones - (size_t)n * larg);
      if (q->left + xmax > x1) xmax = x1 - q->left;
      for (x = 0; x < xmax; x++) {
        int c = s[x];
        if (c == transp || c >= palN) continue;
        o[q->left + x] = pal[c];
      }
    }
  }
  d->prev = i;
  d->next = (i + 1) % d->nq;

  // Rows (and columns) of the OUTPUT that the dirty area touches.
  if (dx1 <= dx0 || dy1 <= dy0) { *y0s = *y1s = 0; return i; }
  { int oy0 = 0, oy1 = d->outH, ox0 = 0, ox1 = d->outW;
    while (oy0 < d->outH && d->linY[oy0 + 1] <= dy0) oy0++;
    while (oy1 > oy0 && d->linY[oy1 - 1] >= dy1) oy1--;
    while (ox0 < d->outW && d->colX[ox0 + 1] <= dx0) ox0++;
    while (ox1 > ox0 && d->colX[ox1 - 1] >= dx1) ox1--;
    reduce(d, ox0, oy0, ox1, oy1);
    *y0s = oy0; *y1s = oy1; }
  return i;
}

// ---------------------------------------------------------------- decode thread
//
// ONE PTHREAD PER ANIMATING GIF (and only one GIF animates at a time: the
// focused one). It decodes GIF_QUEUE frames ahead and sleeps when the queue
// fills; the main thread takes a ready slice without waiting for anything.
// Each queue slot has its own buffer, and ownership passes through an atomic
// (`cheio`): 0 = the decode thread's, 1 = the consumer's. No locks, no
// Atomics.wait on the main thread (on Tizen that freezes the page).
//
// WHO FREES AND WHO LEAVES LAST (`refs`): gif_thread_close does not wait for
// the thread to finish — it only signals. The thread finishes the frame it is
// on and releases everything.

struct GifThread {
  GifDec *dec;
  int outW, outH, nq, nominal;
  unsigned char *track[GIF_QUEUE];
  int frame_[GIF_QUEUE], lag[GIF_QUEUE], y0[GIF_QUEUE], y1[GIF_QUEUE];
  atomic_int full[GIF_QUEUE];
  atomic_int stop;
  atomic_int refs;
  int rd;                       // only the consumer touches it
  atomic_int medFrames;
  atomic_llong medUs;
};

static double nowMs(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return t.tv_sec * 1000.0 + t.tv_nsec / 1e6;
}

static void releaseThread(GifThread *f) {
  int i;
  if (atomic_fetch_sub(&f->refs, 1) != 1) return;
  gif_dec_close(f->dec);
  for (i = 0; i < GIF_QUEUE; i++) free(f->track[i]);
  free(f);
}

static void *threadDecode(void *arg) {
  GifThread *f = (GifThread *)arg;
  int wr = 0;
  size_t line = (size_t)f->outW * 4;
  while (!atomic_load(&f->stop)) {
    int y0, y1, k;
    double t0;
    if (atomic_load_explicit(&f->full[wr], memory_order_acquire)) {
      // Queue full: the nearest frame only comes due after a whole delay
      // (20 ms at minimum), so a 4 ms nap delays nothing.
      struct timespec z = { 0, 4 * 1000 * 1000 };
      nanosleep(&z, NULL);
      continue;
    }
    t0 = nowMs();
    k = gif_dec_next(f->dec, &y0, &y1);
    if (k < 0) break;
    if (y1 > y0)
      memcpy(f->track[wr], gif_dec_out(f->dec) + (size_t)y0 * line, (size_t)(y1 - y0) * line);
    f->frame_[wr] = k;
    f->lag[wr] = gif_dec_delay(f->dec, k);
    f->y0[wr] = y0;
    f->y1[wr] = y1;
    atomic_fetch_add(&f->medFrames, 1);
    atomic_fetch_add(&f->medUs, (long long)((nowMs() - t0) * 1000.0));
    atomic_store_explicit(&f->full[wr], 1, memory_order_release);
    wr = (wr + 1) % GIF_QUEUE;
  }
  releaseThread(f);
  return NULL;
}

GifThread *gif_thread_open(unsigned char *b, size_t n, int outW, int outH) {
  GifThread *f;
  pthread_t t;
  int i;
  GifDec *d = gif_dec_open(b, n, outW, outH);
  if (!d) return NULL;
  f = (GifThread *)calloc(1, sizeof *f);
  if (!f) { gif_dec_close(d); return NULL; }
  f->dec = d;
  f->outW = outW; f->outH = outH; f->nq = gif_dec_frames(d);
  for (i = 0; i < f->nq; i++) f->nominal += gif_dec_delay(d, i);
  atomic_init(&f->refs, 2);
  atomic_init(&f->stop, 0);
  for (i = 0; i < GIF_QUEUE; i++) {
    atomic_init(&f->full[i], 0);
    f->track[i] = (unsigned char *)malloc((size_t)outW * outH * 4);
    if (!f->track[i]) break;
  }
  if (i < GIF_QUEUE || pthread_create(&t, NULL, threadDecode, f) != 0) {
    atomic_store(&f->refs, 1);
    releaseThread(f);
    return NULL;
  }
  pthread_detach(t);
  return f;
}

void gif_thread_size(const GifThread *f, int *outW, int *outH, int *frames) {
  if (outW) *outW = f ? f->outW : 0;
  if (outH) *outH = f ? f->outH : 0;
  if (frames) *frames = f ? f->nq : 0;
}

int gif_thread_nominal(const GifThread *f) { return f ? f->nominal : 0; }

int gif_thread_take(GifThread *f, GifTrack *s) {
  int i;
  if (!f || !s) return 0;
  i = f->rd;
  if (!atomic_load_explicit(&f->full[i], memory_order_acquire)) return 0;
  s->frame_ = f->frame_[i];
  s->lag = f->lag[i];
  s->y0 = f->y0[i];
  s->y1 = f->y1[i];
  s->px = f->track[i];
  return 1;
}

void gif_thread_return(GifThread *f) {
  if (!f) return;
  atomic_store_explicit(&f->full[f->rd], 0, memory_order_release);
  f->rd = (f->rd + 1) % GIF_QUEUE;
}

void gif_thread_close(GifThread *f) {
  if (!f) return;
  atomic_store(&f->stop, 1);
  releaseThread(f);
}

void gif_thread_measure(const GifThread *f, int *frames, double *ms) {
  if (frames) *frames = f ? atomic_load(&((GifThread *)f)->medFrames) : 0;
  if (ms) *ms = f ? (double)atomic_load(&((GifThread *)f)->medUs) / 1000.0 : 0.0;
}

// ---------------------------------------------------------------- animacao
#ifdef __EMSCRIPTEN__

// THE APP KEEPS THE TIME, NOT THE BROWSER (#49): the clock is here, and the
// frame only switches when the GIF's own `atraso` expires. Since 1.4.7 the
// app also does the decoding (see "why native" above).
//
// ART NO LONGER BRAKES THE GIF. 1.4.6 held the switch at >= 400 ms while
// there was art in the cache queue on TVs < 4 GB, because each frame was a
// BROWSER decode competing with the art for the main thread and the image
// Worker (profile-screen FPS dropped from 32-36 to 21-24 with the GIF
// animating). Now the decode is an app pthread and the main thread only does
// the glTexSubImage2D of the rows that changed. On the bench
// (tests/gifbanco-tizen.sh, Mac's Chrome) the main thread spends 0.09 to
// 0.22 ms per GIF frame, with no screen frame above 50 ms because of it; the
// rule left with its cause.
// NOT MEASURED: what the decode pthread (1 to 4 ms per frame on the Mac,
// several times that on the TV's CPU) takes from the art on the other cores.
// If the TV shows art lagging with a GIF animating, this is where to come back.

static GLuint tex;
static char   stuck[512];
static int    texW, texH;
static GifThread *thread;
static int    threadW, threadH, threadQ, screenW, screenH, nominal;
static int    showed;            // the texture already holds a frame of this GIF
static double nextSwap;          // instant (ms) at which the frame on screen expires
// THE FULL LAP, a single log line: it is what says whether the GIF keeps its
// pace (#84 is exactly this line, "198 quadros em 27604 ms").
static double startBack;
static int    countedBack;
// The pinned GIF exceeded the budget: gif_texture returns 0 without rereading
// the file until the path changes (or gif_stop/gif_idle releases it).
static int    refused;
// Last time someone asked for gif_texture (ms). It is what gif_idle looks at.
static double lastUse;
#ifndef NV_GIF_IDLE_MS
#define NV_GIF_IDLE_MS 1500
#endif
// A delay greater than this (the decode thread did not keep up with the GIF)
// is not paid for by catching up: the clock realigns to now.
#define NV_GIF_REALIGN_MS 250.0

static void releaseThreadCurrent(void) {
  if (thread) gif_thread_close(thread);
  thread = NULL;
  showed = 0;
}

// Opens the decode thread for `caminho` on a card of `largTarget`. Leaves `fio`
// NULL when the GIF does not animate (and `recusado` when it is due to the budget).
static void open_(const char *path_str, int largTarget) {
  size_t n = 0, cost, orc;
  unsigned char *b = readAll(path_str, &n);
  GifFrame q0[2];
  if (!b) return;
  if (gif_map(b, n, q0, 2) < 2) { free(b); return; }
  screenW = b[6] | (b[7] << 8);
  screenH = b[8] | (b[9] << 8);
  gif_size_out(screenW, screenH, largTarget, &threadW, &threadH);
  thread = gif_thread_open(b, n, threadW, threadH);      // dono de `b` daqui em diante
  if (!thread) {
    printf("[gif] %dx%d: decoder didn't open (screen over %d px or no memory): keeping the photo\n",
           screenW, screenH, GIF_SCREEN_MAX);
    fflush(stdout);
    refused = 1;
    return;
  }
  gif_thread_size(thread, NULL, NULL, &threadQ);
  // THE BUDGET (1.4.6) still holds: refused, the still photo stays.
  cost = gif_cost(threadQ, screenW, screenH);
  orc = budget();
  if (orc != GIF_NO_CEILING && cost > orc) {
    printf("[gif] %d frames %dx%d = %u MB per loop, over the budget of %u MB: keeping the first frame\n",
           threadQ, screenW, screenH, (unsigned)(cost / (1024 * 1024)), (unsigned)(orc / (1024 * 1024)));
    fflush(stdout);
    releaseThreadCurrent();
    refused = 1;
    return;
  }
  nominal = gif_thread_nominal(thread);
  texW = texH = 0;
  nextSwap = 0.0;
  startBack = 0.0;
  countedBack = 0;
  printf("[gif] %d frames %dx%d -> %dx%d, %d ms per loop: native decode on its own thread\n",
         threadQ, screenW, screenH, threadW, threadH, nominal);
  fflush(stdout);
}

static void raise_(const GifTrack *f) {
  glBindTexture(GL_TEXTURE_2D, tex);
  if (texW != threadW || texH != threadH) {
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, threadW, threadH, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    texW = threadW; texH = threadH;
  }
  // ONLY THE ROWS THAT CHANGED. Whole rows are contiguous in the buffer, so
  // a slice is a single glTexSubImage2D (WebGL 1 has no UNPACK_ROW_LENGTH).
  if (f->y1 > f->y0)
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, f->y0, threadW, f->y1 - f->y0,
                    GL_RGBA, GL_UNSIGNED_BYTE, f->px);
}

GLuint gif_texture(const char *path_str, int largTarget) {
  double now;
  int k;
  if (!path_str || !path_str[0] || largTarget < 8) return 0;
  now = emscripten_get_now();
  lastUse = now;
  if (!budget()) return 0;

  if (strcmp(stuck, path_str)) {
    releaseThreadCurrent();
    refused = 0;
    snprintf(stuck, sizeof stuck, "%s", path_str);
    open_(path_str, largTarget);
  } else if (thread && largTarget > threadW + threadW / 4 && threadW < screenW) {
    // THE CARD GREW (focus enlarges the avatar): the small output would be
    // blurry. Reopens larger; until the first new frame the caller holds the
    // texture it already has.
    releaseThreadCurrent();
    open_(path_str, largTarget);
  }
  if (refused || !thread) return 0;
  if (!tex) {
    glGenTextures(1, &tex);
    if (!tex) return 0;
  }

  // Uploads what came due. More than one slice per call when whoever draws
  // fell behind (TV at 20 fps, GIF at 30): the slices add up, none may be skipped.
  for (k = 0; k < GIF_QUEUE; k++) {
    GifTrack f;
    if (showed && now < nextSwap) break;
    if (!gif_thread_take(thread, &f)) break;
    raise_(&f);
    gif_thread_return(thread);
    if (!showed) {
      showed = 1;
      nextSwap = now + f.lag;
      startBack = now;
      continue;
    }
    // Clock anchored on the PREVIOUS expiry, not on `agora`: arriving 20 ms
    // late on one frame does not push back all the following ones.
    nextSwap += f.lag;
    if (f.frame_ == 0 && !countedBack) {
      int nq = 0; double ms = 0.0;
      countedBack = 1;
      gif_thread_measure(thread, &nq, &ms);
      printf("[gif] looped through %d frames in %.0f ms (nominal %d ms; decode %.1f ms per frame)\n",
             threadQ, now - startBack, nominal, nq ? ms / nq : 0.0);
      fflush(stdout);
    }
  }
  if (showed && now - nextSwap > NV_GIF_REALIGN_MS) nextSwap = now;
  return showed ? tex : 0;
}

void gif_stop(void) {
  if (!stuck[0]) return;
  releaseThreadCurrent();
  stuck[0] = 0;
  texW = texH = 0;
  nextSwap = 0.0;
  startBack = 0.0;
  countedBack = 0;
  refused = 0;
}

// The texture `tex` does NOT go away: it is small (the card's size) and the
// caller keeps its name between samples; deleting it would leave that name
// pointing at nothing.
void gif_idle(void) {
  double now;
  if (!stuck[0]) return;
  now = emscripten_get_now();
  if (now - lastUse < NV_GIF_IDLE_MS) return;
  if (!refused) {
    printf("[gif] nobody has drawn the GIF for %.0f ms: animation released\n", now - lastUse);
    fflush(stdout);
  }
  gif_stop();
}

int gif_refused(const char *path_str) {
  return path_str && stuck[0] && refused && !strcmp(stuck, path_str);
}

#else   /* webOS and Mac: no animation. See the header of gif.h. */

GLuint gif_texture(const char *path_str, int largTarget) {
  (void)path_str; (void)largTarget;
  return 0;
}
void gif_stop(void) {}
void gif_idle(void) {}
int gif_refused(const char *path_str) { (void)path_str; return 0; }

#endif
