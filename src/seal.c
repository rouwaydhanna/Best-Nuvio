#include "seal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// --- SHA-256 ---------------------------------------------------------------------
typedef struct { uint32_t h[8]; uint8_t block[64]; size_t used; uint64_t total; } Sha;

static const uint32_t K[64] = {
  0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
  0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
  0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
  0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
  0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
  0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
  0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
  0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2 };

static uint32_t ror(uint32_t x, int n) { return x >> n | x << (32 - n); }

static void shaBlock(Sha *s, const uint8_t *p) {
  uint32_t w[64], v[8];
  for (int i = 0; i < 16; i++) w[i] = (uint32_t)p[i * 4] << 24 | (uint32_t)p[i * 4 + 1] << 16 | (uint32_t)p[i * 4 + 2] << 8 | p[i * 4 + 3];
  for (int i = 16; i < 64; i++)
    w[i] = w[i - 16] + (ror(w[i - 15], 7) ^ ror(w[i - 15], 18) ^ w[i - 15] >> 3) +
           w[i - 7] + (ror(w[i - 2], 17) ^ ror(w[i - 2], 19) ^ w[i - 2] >> 10);
  memcpy(v, s->h, sizeof v);
  for (int i = 0; i < 64; i++) {
    uint32_t a = v[7] + (ror(v[4], 6) ^ ror(v[4], 11) ^ ror(v[4], 25)) + ((v[4] & v[5]) ^ (~v[4] & v[6])) + K[i] + w[i];
    uint32_t b = (ror(v[0], 2) ^ ror(v[0], 13) ^ ror(v[0], 22)) + ((v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]));
    memmove(v + 1, v, 7 * sizeof *v);
    v[4] += a; v[0] = a + b;
  }
  for (int i = 0; i < 8; i++) s->h[i] += v[i];
}
static void shaStart(Sha *s) {
  static const uint32_t H[8] = { 0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19 };
  memcpy(s->h, H, sizeof H); s->used = 0; s->total = 0;
}
static void shaAdd(Sha *s, const void *data, size_t n) {
  const uint8_t *p = data;
  s->total += n;
  while (n) {
    size_t k = 64 - s->used < n ? 64 - s->used : n;
    memcpy(s->block + s->used, p, k);
    s->used += k; p += k; n -= k;
    if (s->used == 64) { shaBlock(s, s->block); s->used = 0; }
  }
}
static void shaEnd(Sha *s, uint8_t out[32]) {
  uint64_t bits = s->total * 8;
  uint8_t tail[72] = { 0x80 }, len[8];
  for (int i = 0; i < 8; i++) len[i] = (uint8_t)(bits >> (56 - 8 * i));
  shaAdd(s, tail, (s->used < 56 ? 56 : 120) - s->used);
  shaAdd(s, len, 8);
  for (int i = 0; i < 32; i++) out[i] = (uint8_t)(s->h[i / 4] >> (24 - 8 * (i % 4)));
}
void seal_sha256(const void *data, size_t n, uint8_t out[32]) {
  Sha s; shaStart(&s); shaAdd(&s, data, n); shaEnd(&s, out);
}

// --- HMAC ------------------------------------------------------------------------
void seal_hmac(const void *key, size_t nKey, const void *data, size_t n, uint8_t out[32]) {
  uint8_t k[64] = { 0 }, pad[64];
  Sha s;
  if (nKey > 64) seal_sha256(key, nKey, k); else memcpy(k, key, nKey);
  for (int i = 0; i < 64; i++) pad[i] = k[i] ^ 0x36;
  shaStart(&s); shaAdd(&s, pad, 64); shaAdd(&s, data, n); shaEnd(&s, out);
  for (int i = 0; i < 64; i++) pad[i] = k[i] ^ 0x5c;
  shaStart(&s); shaAdd(&s, pad, 64); shaAdd(&s, out, 32); shaEnd(&s, out);
}

// --- ChaCha20 --------------------------------------------------------------------
static void quarter(uint32_t *x, int a, int b, int c, int d) {
  x[a] += x[b]; x[d] = ror(x[d] ^ x[a], 16);
  x[c] += x[d]; x[b] = ror(x[b] ^ x[c], 20);
  x[a] += x[b]; x[d] = ror(x[d] ^ x[a], 24);
  x[c] += x[d]; x[b] = ror(x[b] ^ x[c], 25);
}
static uint32_t little(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
void seal_chacha20(const uint8_t key[32], uint32_t counter, const uint8_t nonce[12], uint8_t *data, size_t n) {
  uint32_t s[16] = { 0x61707865, 0x3320646e, 0x79622d32, 0x6b206574 }, x[16];
  for (int i = 0; i < 8; i++) s[4 + i] = little(key + i * 4);
  for (int i = 0; i < 3; i++) s[13 + i] = little(nonce + i * 4);
  for (size_t at = 0; at < n; at += 64) {
    s[12] = counter++;
    memcpy(x, s, sizeof x);
    for (int i = 0; i < 10; i++) {
      quarter(x, 0, 4, 8, 12); quarter(x, 1, 5, 9, 13); quarter(x, 2, 6, 10, 14); quarter(x, 3, 7, 11, 15);
      quarter(x, 0, 5, 10, 15); quarter(x, 1, 6, 11, 12); quarter(x, 2, 7, 8, 13); quarter(x, 3, 4, 9, 14);
    }
    for (int i = 0; i < 64 && at + (size_t)i < n; i++) data[at + (size_t)i] ^= (uint8_t)((x[i / 4] + s[i / 4]) >> (8 * (i % 4)));
  }
}

// --- the envelope ----------------------------------------------------------------
#define HEAD 20      // "RFS1" and the random bytes
#define TAIL 32

static void keyFor(const char *secret, const char *use, const uint8_t *salt, uint8_t out[32]) {
  char what[64];
  size_t n = (size_t)snprintf(what, sizeof what - 16, "roroflix %s", use);
  if (salt) { memcpy(what + n, salt, 16); n += 16; }
  seal_hmac(secret, strlen(secret), what, n, out);
}

static int same(const uint8_t *a, const uint8_t *b, size_t n) {
  uint8_t d = 0;
  while (n--) d |= *a++ ^ *b++;
  return !d;
}

unsigned char *seal(const char *secret, const void *text, size_t n, size_t *nOut) {
  static const uint8_t ZERO[12];
  uint8_t key[32];
  FILE *f;
  unsigned char *out;
  if (!secret || !*secret || !(out = malloc(HEAD + n + TAIL))) return NULL;
  memcpy(out, "RFS1", 4);
  f = fopen("/dev/urandom", "rb");
  if (!f || fread(out + 4, 1, 16, f) != 16) { if (f) fclose(f); free(out); return NULL; }
  fclose(f);
  if (n) memcpy(out + HEAD, text, n);
  keyFor(secret, "words", out + 4, key);
  seal_chacha20(key, 1, ZERO, out + HEAD, n);
  keyFor(secret, "stamp", out + 4, key);
  seal_hmac(key, 32, out, HEAD + n, out + HEAD + n);
  memset(key, 0, sizeof key);
  *nOut = HEAD + n + TAIL;
  return out;
}

unsigned char *unseal(const char *secret, const void *sealed, size_t n, size_t *nOut) {
  static const uint8_t ZERO[12];
  const uint8_t *in = sealed;
  uint8_t key[32], stamp[32];
  unsigned char *out;
  if (!secret || !*secret || n < HEAD + TAIL || memcmp(in, "RFS1", 4)) return NULL;
  keyFor(secret, "stamp", in + 4, key);
  seal_hmac(key, 32, in, n - TAIL, stamp);
  if (!same(stamp, in + n - TAIL, 32)) return NULL;
  n -= HEAD + TAIL;
  if (!(out = malloc(n + 1))) return NULL;
  memcpy(out, in + HEAD, n);
  out[n] = 0;
  keyFor(secret, "words", in + 4, key);
  seal_chacha20(key, 1, ZERO, out, n);
  memset(key, 0, sizeof key);
  if (nOut) *nOut = n;
  return out;
}

void seal_name(const char *secret, char dst[17]) {
  uint8_t h[32];
  keyFor(secret ? secret : "", "name", NULL, h);
  for (int i = 0; i < 8; i++) snprintf(dst + i * 2, 3, "%02x", h[i]);
}
