#include "qr.h"
#include <string.h>

// --------------------------------------------------------------- tables
//
// Versions 1..6, correction L. Each row: total codewords, correction codewords
// PER BLOCK, and number of blocks. Numbers from ISO 18004; version 6 is the
// only one of these that splits into two blocks, and that is why the
// interleaving below is generic instead of assuming a single block.
static const struct { int total, ecByBlock, blocks; } SEE[7] = {
  { 0,   0,  0 },
  { 26,  7,  1 },
  { 44, 10,  1 },
  { 70, 15,  1 },
  { 100,20,  1 },
  { 134,26,  1 },
  { 172,18,  2 }
};

// Center of the single alignment pattern of each version (the other center is
// always 6, and the three combinations with it fall on top of the finders).
static const int ALIGNS[7] = { 0, 0, 18, 22, 26, 30, 34 };

// --------------------------------------------------------------- GF(256)

static unsigned char gfExp[512], gfLog[256];

static void gfStart(void) {
  int i, x = 1;
  if (gfExp[0]) return;
  for (i = 0; i < 255; i++) {
    gfExp[i] = (unsigned char)x;
    gfLog[x] = (unsigned char)i;
    x <<= 1;
    if (x & 0x100) x ^= 0x11D;   // polinomio primitivo do QR
  }
  for (i = 255; i < 512; i++) gfExp[i] = gfExp[i - 255];
}

static unsigned char gfMul(unsigned char a, unsigned char b) {
  if (!a || !b) return 0;
  return gfExp[gfLog[a] + gfLog[b]];
}

// Polynomial division: the remainder is the correction codewords.
static void rs(const unsigned char *data, int nData, int nEc, unsigned char *out2) {
  unsigned char ger[32], rest[32];
  int i, j, degree = 1;
  gfStart();
  memset(ger, 0, sizeof ger);
  ger[0] = 1;
  // Generator = product of (x - a^i). Built in place, from degree 1 up.
  for (i = 0; i < nEc; i++) {
    for (j = degree; j > 0; j--) ger[j] = (unsigned char)(ger[j - 1] ^ gfMul(ger[j], gfExp[i]));
    ger[0] = gfMul(ger[0], gfExp[i]);
    degree++;
  }
  memset(rest, 0, sizeof rest);
  for (i = 0; i < nData; i++) {
    unsigned char factor = (unsigned char)(data[i] ^ rest[0]);
    memmove(rest, rest + 1, (size_t)nEc - 1);
    rest[nEc - 1] = 0;
    for (j = 0; j < nEc; j++) rest[j] ^= gfMul(ger[nEc - 1 - j], factor);
  }
  memcpy(out2, rest, (size_t)nEc);
}

// --------------------------------------------------------------- matriz

// `func` marks the FUNCTION modules (finders, timing, format): they receive no
// data nor mask. Without this separate mark, the mask would invert the timing
// pattern and no reader would find the symbol.
static unsigned char func[QR_MAX_SIDE * QR_MAX_SIDE];

static void by(Qr *q, int x, int y, int v) {
  if (x < 0 || y < 0 || x >= q->side || y >= q->side) return;
  q->m[y * q->side + x] = (unsigned char)(v ? 1 : 0);
}
static int take(const Qr *q, int x, int y) { return q->m[y * q->side + x]; }
static void mark(const Qr *q, int x, int y) {
  if (x < 0 || y < 0 || x >= q->side || y >= q->side) return;
  func[y * q->side + x] = 1;
}
static int ehFunc(const Qr *q, int x, int y) { return func[y * q->side + x]; }

static void locator(Qr *q, int cx, int cy) {
  int dx, dy;
  // Includes the separator strip (radius 4), which is light and is also function.
  for (dy = -4; dy <= 4; dy++) {
    for (dx = -4; dx <= 4; dx++) {
      int x = cx + dx, y = cy + dy;
      int d = (dx < 0 ? -dx : dx) > (dy < 0 ? -dy : dy) ? (dx < 0 ? -dx : dx) : (dy < 0 ? -dy : dy);
      if (x < 0 || y < 0 || x >= q->side || y >= q->side) continue;
      by(q, x, y, d != 2 && d != 4);
      mark(q, x, y);
    }
  }
}

static void alignment(Qr *q, int cx, int cy) {
  int dx, dy;
  for (dy = -2; dy <= 2; dy++) {
    for (dx = -2; dx <= 2; dx++) {
      int d = (dx < 0 ? -dx : dx) > (dy < 0 ? -dy : dy) ? (dx < 0 ? -dx : dx) : (dy < 0 ? -dy : dy);
      by(q, cx + dx, cy + dy, d != 1);
      mark(q, cx + dx, cy + dy);
    }
  }
}

static void defaults(Qr *q, int version) {
  int i, n = q->side;
  memset(func, 0, sizeof func);
  memset(q->m, 0, sizeof q->m);

  locator(q, 3, 3);
  locator(q, n - 4, 3);
  locator(q, 3, n - 4);

  for (i = 8; i < n - 8; i++) {          // padroes de tempo
    by(q, i, 6, !(i & 1)); mark(q, i, 6);
    by(q, 6, i, !(i & 1)); mark(q, 6, i);
  }
  if (version >= 2) alignment(q, ALIGNS[version], ALIGNS[version]);

  by(q, 8, n - 8, 1); mark(q, 8, n - 8);   // modulo escuro fixo

  // Format area: reserved now, written after choosing the mask.
  for (i = 0; i <= 8; i++) { mark(q, i, 8); mark(q, 8, i); }
  for (i = 0; i < 8; i++)  { mark(q, n - 1 - i, 8); mark(q, 8, n - 1 - i); }
}

// --------------------------------------------------------------- mascara

static int mask(int m, int x, int y) {
  switch (m) {
    case 0: return ((y + x) & 1) == 0;
    case 1: return (y & 1) == 0;
    case 2: return (x % 3) == 0;
    case 3: return ((y + x) % 3) == 0;
    case 4: return (((y / 2) + (x / 3)) & 1) == 0;
    case 5: return ((y * x) % 2 + (y * x) % 3) == 0;
    case 6: return (((y * x) % 2 + (y * x) % 3) & 1) == 0;
    default:return (((y + x) % 2 + (y * x) % 3) & 1) == 0;
  }
}

// The four penalties of the standard. Without them the symbol is still valid,
// but it picks bad masks and reading fails at an angle or in low light.
static int penalty(const Qr *q) {
  int n = q->side, p = 0, x, y, dark = 0;

  for (y = 0; y < n; y++) {          // N1: runs of 5 or more
    int race = 1;
    for (x = 1; x < n; x++) {
      if (take(q, x, y) == take(q, x - 1, y)) { race++; }
      else { if (race >= 5) p += 3 + (race - 5); race = 1; }
    }
    if (race >= 5) p += 3 + (race - 5);
  }
  for (x = 0; x < n; x++) {
    int race = 1;
    for (y = 1; y < n; y++) {
      if (take(q, x, y) == take(q, x, y - 1)) { race++; }
      else { if (race >= 5) p += 3 + (race - 5); race = 1; }
    }
    if (race >= 5) p += 3 + (race - 5);
  }
  for (y = 0; y + 1 < n; y++)        // N2: 2x2 blocks of the same color
    for (x = 0; x + 1 < n; x++) {
      int v = take(q, x, y);
      if (v == take(q, x + 1, y) && v == take(q, x, y + 1) && v == take(q, x + 1, y + 1))
        p += 3;
    }
  // N3: the 1:1:3:1:1 pattern with four light modules on one side — the same
  // design as the finder, which would confuse the reader if it appeared in the
  // middle of the data.
  for (y = 0; y < n; y++)
    for (x = 0; x < n; x++) {
      static const int target[7] = { 1, 0, 1, 1, 1, 0, 1 };
      int k, hits;
      if (x + 7 <= n) {
        hits = 1;
        for (k = 0; k < 7; k++) if (take(q, x + k, y) != target[k]) { hits = 0; break; }
        if (hits) {
          int before = 1, after = 1;
          for (k = 1; k <= 4; k++) if (x - k < 0 || take(q, x - k, y)) { before = 0; break; }
          for (k = 0; k < 4; k++) if (x + 7 + k >= n || take(q, x + 7 + k, y)) { after = 0; break; }
          if (before || after) p += 40;
        }
      }
      if (y + 7 <= n) {
        hits = 1;
        for (k = 0; k < 7; k++) if (take(q, x, y + k) != target[k]) { hits = 0; break; }
        if (hits) {
          int before = 1, after = 1;
          for (k = 1; k <= 4; k++) if (y - k < 0 || take(q, x, y - k)) { before = 0; break; }
          for (k = 0; k < 4; k++) if (y + 7 + k >= n || take(q, x, y + 7 + k)) { after = 0; break; }
          if (before || after) p += 40;
        }
      }
      if (take(q, x, y)) dark++;
    }
  { int total = n * n;               // N4: desequilibrio entre claro e escuro
    int pct = dark * 100 / total;
    int k = (pct >= 50 ? pct - 50 : 50 - pct) / 5;
    p += k * 10; }
  return p;
}

// --------------------------------------------------------------- formato

static void writeFormat(Qr *q, int m) {
  int n = q->side, i;
  // L = 01. BCH(15,5) with generator 0x537 and final mask 0x5412 — both
  // numbers are from the standard; the final XOR exists so the format never
  // comes out all zero, which would be indistinguishable from a blank area.
  unsigned data = (unsigned)((1 << 3) | m);
  unsigned bch = data << 10;
  for (i = 14; i >= 10; i--) if (bch & (1u << i)) bch ^= 0x537u << (i - 10);
  { unsigned f = ((data << 10) | bch) ^ 0x5412u;
    // ORDER: the first position receives the MOST significant bit, not the
    // least. This was the mistake that cost the most time — written backwards
    // the symbol draws perfectly, the finders are right, the eye sees nothing
    // wrong, and NO reader decodes. Checked by reading the format of a symbol
    // generated by another implementation and comparing with the value computed
    // here.
    #define BIT_F(k) ((f >> (14 - (k))) & 1)
    for (i = 0; i <= 5; i++)  by(q, i, 8, BIT_F(i));
    by(q, 7, 8, BIT_F(6));
    by(q, 8, 8, BIT_F(7));
    by(q, 8, 7, BIT_F(8));
    for (i = 9; i <= 14; i++) by(q, 8, 14 - i, BIT_F(i));
    // Second copy: the first 7 bits go down COLUMN 8 from the base, and the last 8
    // run along ROW 8 to the right edge. The split is NOT 8+7 like the first
    // copy's.
    for (i = 0; i <= 6; i++)  by(q, 8, n - 1 - i, BIT_F(i));
    for (i = 7; i <= 14; i++) by(q, n - 15 + i, 8, BIT_F(i));
    #undef BIT_F
  }
}

// --------------------------------------------------------------- geracao

int qr_generate(Qr *q, const char *text) {
  unsigned char bits[200], blocks[172], out2[172];
  int nText, version, nData, i, j, b;
  int nBits = 0;

  if (!q || !text) return 0;
  memset(q, 0, sizeof *q);
  nText = (int)strlen(text);
  if (nText <= 0) return 0;

  // Smallest version that fits. The byte mode header costs 12 bits (4 of mode +
  // 8 of count), which gives 1.5 bytes — that is why the calculation uses bits
  // and not bytes.
  for (version = 1; version <= 6; version++) {
    nData = SEE[version].total - SEE[version].ecByBlock * SEE[version].blocks;
    if (4 + 8 + nText * 8 <= nData * 8) break;
  }
  if (version > 6) return 0;
  nData = SEE[version].total - SEE[version].ecByBlock * SEE[version].blocks;

  // --- fluxo de bits
  memset(bits, 0, sizeof bits);
  { int k;
    #define BY_BITS(value, howmany) \
      for (k = (howmany) - 1; k >= 0; k--) { \
        if (((value) >> k) & 1) bits[nBits >> 3] |= (unsigned char)(0x80 >> (nBits & 7)); \
        nBits++; }
    BY_BITS(4, 4);            // modo byte
    BY_BITS(nText, 8);       // contagem (8 bits ate a versao 9)
    for (i = 0; i < nText; i++) { BY_BITS((unsigned char)text[i], 8); }
    // Terminator of up to 4 zeros and byte alignment; then the standard's
    // alternating padding.
    { int missing = nData * 8 - nBits;
      int term = missing > 4 ? 4 : missing;
      BY_BITS(0, term); }
    while (nBits & 7) { BY_BITS(0, 1); }
    #undef BY_BITS
  }
  { int nBytes = nBits / 8, toggles = 0;
    while (nBytes < nData) bits[nBytes++] = (toggles++ & 1) ? 0x11 : 0xEC; }

  // --- blocos e entrelacamento
  { int nBlocks = SEE[version].blocks, nEc = SEE[version].ecByBlock;
    int short_ = nData / nBlocks, rest = nData % nBlocks;
    int off = 0, maxLen = 0;
    unsigned char ec[8][32];
    int size[8], ini[8];
    for (b = 0; b < nBlocks; b++) {
      size[b] = short_ + (b >= nBlocks - rest ? 1 : 0);
      ini[b] = off;
      off += size[b];
      if (size[b] > maxLen) maxLen = size[b];
      rs(bits + ini[b], size[b], nEc, ec[b]);
    }
    off = 0;
    for (i = 0; i < maxLen; i++)
      for (b = 0; b < nBlocks; b++)
        if (i < size[b]) blocks[off++] = bits[ini[b] + i];
    for (i = 0; i < nEc; i++)
      for (b = 0; b < nBlocks; b++)
        blocks[off++] = ec[b][i];
    memcpy(out2, blocks, (size_t)off);
  }

  // --- matriz
  q->side = 17 + 4 * version;
  defaults(q, version);

  // Zigzag from bottom to top, in column pairs, skipping column 6 (vertical
  // timing pattern).
  { int bit = 0, total = SEE[version].total * 8;
    int col, line, up = 1;
    for (col = q->side - 1; col > 0; col -= 2) {
      if (col == 6) col--;
      for (i = 0; i < q->side; i++) {
        line = up ? q->side - 1 - i : i;
        for (j = 0; j < 2; j++) {
          int x = col - j;
          if (ehFunc(q, x, line)) continue;
          if (bit < total) {
            by(q, x, line, (out2[bit >> 3] >> (7 - (bit & 7))) & 1);
            bit++;
          }
        }
      }
      up = !up;
    }
  }

  // --- mask: applies all 8, scores, keeps the best
  { int best = -1, bestP = 0;
    unsigned char base[QR_MAX_SIDE * QR_MAX_SIDE];
    memcpy(base, q->m, sizeof base);
    for (i = 0; i < 8; i++) {
      int p, x, y;
      memcpy(q->m, base, sizeof base);
      for (y = 0; y < q->side; y++)
        for (x = 0; x < q->side; x++)
          if (!ehFunc(q, x, y) && mask(i, x, y))
            q->m[y * q->side + x] ^= 1;
      writeFormat(q, i);
      p = penalty(q);
      if (best < 0 || p < bestP) { best = i; bestP = p; }
    }
    memcpy(q->m, base, sizeof base);
    { int x, y;
      for (y = 0; y < q->side; y++)
        for (x = 0; x < q->side; x++)
          if (!ehFunc(q, x, y) && mask(best, x, y))
            q->m[y * q->side + x] ^= 1; }
    writeFormat(q, best);
  }
  return 1;
}
