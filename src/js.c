#include "js.h"
#include <time.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>

static const char *skips(const char *p) {
  while (*p && (unsigned char)*p <= ' ') p++;
  return p;
}

const char *js_end(const char *p) {
  int prof = 0, text = 0;
  char opens = *p, closes = (opens == '[') ? ']' : '}';
  if (opens != '[' && opens != '{') return p;
  for (; *p; p++) {
    // An answer cut right after a backslash ends there: skipping two would jump
    // over the end of the text.
    if (text) { if (*p == '\\' && p[1]) p++; else if (*p == '"') text = 0; continue; }
    if (*p == '"') text = 1;
    else if (*p == opens) prof++;
    else if (*p == closes && --prof == 0) return p + 1;
  }
  return p;
}

// Finds `"chave"` within the range, ignoring occurrences inside strings.
//
// SEARCH LIMITED TO [ini,fim), not strstr. Measured in a Samsung log
// (Tizen 9, 2 GB, 20/09/2026): 256 collection folders coming from the account cost
// 12.4 s of stalled main thread — `upd=12737` in the [quadro] — and 157 folders,
// 1.2 s. strstr looked for the key up to the END OF THE WHOLE DOCUMENT and only
// then did the range reject the match: each key absent from a folder
// (heroBackdropUrl, focusGifUrl, genre...) was a scan of the entire blob, and
// there are eight such keys per folder. Quadratic in the number of folders, and
// profile selection and sync paid for it. Now the scan stops at `fim`.
static const char *findsKeyEm(const char *ini, const char *end_pos, const char *search, size_t n) {
  const char *p = ini;
  if (!end_pos) end_pos = ini + strlen(ini);
  while (p + n <= end_pos && (p = memchr(p, '"', (size_t)(end_pos - p))) != NULL) {
    if (p + n > end_pos) return NULL;
    if (!memcmp(p, search, n)) return p;
    p++;
  }
  return NULL;
}
static const char *findsKey(const char *ini, const char *end_pos, const char *key2) {
  char search[64];
  const char *p = ini;
  size_t n;
  snprintf(search, sizeof search, "\"%s\"", key2);
  n = strlen(search);
  if (!end_pos) end_pos = ini + strlen(ini);
  while ((p = findsKeyEm(p, end_pos, search, n)) != NULL) {
    { const char *q = skips(p + n);
      if (*q == ':') return q + 1; }
    p += n;
  }
  return NULL;
}

// \uXXXX BECOMES UTF-8, not a space. PHP json_encode — what every Xtream
// Codes panel runs — escapes EVERY non-ASCII character by default, so
// "Notícias" is the common case, not the exception, and it became "Not cias" on screen.
// Surrogate pair (emoji, which channel addons put in the name) becomes a
// 4-byte codepoint. Invalid sequence becomes a space, as before. Returns
// how many characters of `p` (after the 'u') were consumed: 4 or 10.
static int hexVal(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}
static int hex4(const char *p, unsigned *v) {
  int i, h; *v = 0;
  for (i = 0; i < 4; i++) { h = hexVal(p[i]); if (h < 0) return 0; *v = (*v << 4) | (unsigned)h; }
  return 1;
}
static int escapeU(const char *p, char *dst, size_t *k, size_t size) {
  unsigned cp, lo;
  int used = 4;
  if (!hex4(p, &cp)) { if (*k + 1 < size) dst[(*k)++] = ' '; return 0; }
  if (cp >= 0xD800 && cp <= 0xDBFF && p[4] == '\\' && p[5] == 'u' && hex4(p + 6, &lo) &&
      lo >= 0xDC00 && lo <= 0xDFFF) {
    cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
    used = 10;
  }
  if (cp < 0x80) { if (*k + 1 < size) dst[(*k)++] = (char)cp; }
  else if (cp < 0x800) { if (*k + 2 < size) { dst[(*k)++] = (char)(0xC0 | (cp >> 6)); dst[(*k)++] = (char)(0x80 | (cp & 0x3F)); } }
  else if (cp < 0x10000) { if (*k + 3 < size) { dst[(*k)++] = (char)(0xE0 | (cp >> 12)); dst[(*k)++] = (char)(0x80 | ((cp >> 6) & 0x3F)); dst[(*k)++] = (char)(0x80 | (cp & 0x3F)); } }
  else { if (*k + 4 < size) { dst[(*k)++] = (char)(0xF0 | (cp >> 18)); dst[(*k)++] = (char)(0x80 | ((cp >> 12) & 0x3F)); dst[(*k)++] = (char)(0x80 | ((cp >> 6) & 0x3F)); dst[(*k)++] = (char)(0x80 | (cp & 0x3F)); } }
  return used;
}

static int textMode(const char *ini, const char *end_pos, const char *key2,
                     char *dst, size_t size, int lines) {
  const char *p = findsKey(ini, end_pos, key2);
  size_t k = 0;
  if (!p) return 0;
  p = skips(p);
  if (*p != '"') return 0;
  p++;
  while (*p && *p != '"' && k + 1 < size) {
    if (*p == '\\' && p[1]) {
      p++;
      if (*p == 'u') { int u = escapeU(p + 1, dst, &k, size); p += 1 + u; continue; }   /* invalid: only the "u" goes out, the rest is text */
      if (*p == 'n' || *p == 't' || *p == 'r') {
        dst[k++] = *p == 'n' && lines ? '\n' : ' ';
        p++;
        continue;
      }
      if (*p == '/' ) { p++; dst[k++] = '/'; continue; }
    }
    dst[k++] = *p++;
  }
  dst[k] = 0;
  return k > 0;
}

int js_text(const char *ini, const char *end_pos, const char *key2,
             char *dst, size_t size) {
  return textMode(ini, end_pos, key2, dst, size, 0);
}

int js_text_lines(const char *ini, const char *end_pos, const char *key2,
                    char *dst, size_t size) {
  return textMode(ini, end_pos, key2, dst, size, 1);
}

static int b64(int c) {
  if (c >= 'A' && c <= 'Z') return c - 'A';
  if (c >= 'a' && c <= 'z') return c - 'a' + 26;
  if (c >= '0' && c <= '9') return c - '0' + 52;
  if (c == '+') return 62;
  if (c == '/') return 63;
  return -1;
}
unsigned char *js_bytes(const char *ini, const char *end_pos, const char *key2, size_t *n) {
  const char *p = findsKey(ini, end_pos, key2), *f;
  unsigned char *out;
  size_t k = 0;
  unsigned acc = 0;
  int bits = 0;
  *n = 0;
  if (!p) return NULL;
  p = skips(p);
  if (*p != '"' || (end_pos && p >= end_pos)) return NULL;
  p++;
  f = end_pos ? memchr(p, '"', (size_t)(end_pos - p)) : strchr(p, '"');
  if (!f) return NULL;
  out = malloc((size_t)(f - p) / 4 * 3 + 4);
  if (!out) return NULL;
  for (; p < f; p++) {
    int v = *p == '\\' ? -2 : b64((unsigned char)*p);
    if (v < 0) continue;   // '=' padding, escapes: skipped
    acc = acc << 6 | (unsigned)v; bits += 6;
    if (bits >= 8) { bits -= 8; out[k++] = (unsigned char)(acc >> bits); }
  }
  *n = k;
  return out;
}

double js_num(const char *ini, const char *end_pos, const char *key2, double default_) {
  char search[64];
  const char *p = ini;
  size_t n;
  snprintf(search, sizeof search, "\"%s\"", key2);
  n = strlen(search);
  if (!end_pos) end_pos = ini + strlen(ini);
  while ((p = findsKeyEm(p, end_pos, search, n)) != NULL) {
    const char *q;
    q = skips(p + n);
    if (*q == ':') {
      q = skips(q + 1);
      // The value may come IN QUOTES. Cinemeta sends `"imdbRating": "8.1"`
      // as a string, and refusing the quote here made js_num return the default —
      // which is why the rating was always 0: neither the IMDb badge in the
      // hero nor the ratings tab ever appeared, with no error anywhere on the path.
      if (*q == '"') q++;
      if ((*q >= '0' && *q <= '9') || *q == '-' || *q == '.') return atof(q);
    }
    p += n;
  }
  return default_;
}

const char *js_array(const char *ini, const char *end_pos, const char *key2) {
  const char *p = findsKey(ini, end_pos, key2);
  if (!p) return NULL;
  p = skips(p);
  if (*p != '[') return NULL;
  p = skips(p + 1);
  return (*p == '{' || *p == '"') ? p : NULL;
}

const char *js_next(const char *endPrev) {
  const char *p = skips(endPrev);
  if (*p == ',') {
    p = skips(p + 1);
    return (*p == '{' || *p == '"') ? p : NULL;
  }
  return NULL;
}

const char *js_root_array(const char *body_text) {
  const char *p;
  if (!body_text) return NULL;
  p = skips(body_text);
  if (*p != '[') return NULL;
  p = skips(p + 1);
  return (*p == '{' || *p == '"') ? p : NULL;
}

int js_raw(const char *ini, const char *end_pos, const char *key2,
             char *dst, size_t size) {
  const char *p = findsKey(ini, end_pos, key2);
  const char *f;
  size_t n;
  if (!p) return 0;
  p = skips(p);
  if (*p == '{' || *p == '[') {
    f = js_end(p);
  } else if (*p == '"') {
    // String: the value may be the serialized JSON itself (the web app accepts
    // both forms). Returns it with the quotes; the consumer decides.
    const char *q = p + 1;
    while (*q && *q != '"') { if (*q == '\\' && q[1]) q++; q++; }
    f = *q ? q + 1 : q;
  } else {
    const char *q = p;
    while (*q && *q != ',' && *q != '}' && *q != ']') q++;
    f = q;
  }
  n = (size_t)(f - p);
  if (n + 1 > size) return 0;
  memcpy(dst, p, n);
  dst[n] = 0;
  return 1;
}

// See the note in js.h. It came from sync_progress.c, where it was private, when the
// second consumer appeared (Trakt's `paused_at`).
long long js_ms_iso(const char *s) {
  struct tm tm;
  int year, month, day, h = 0, m = 0, sec = 0, frac = 0, n;
  char sep;
  time_t t;
  if (!s || !*s) return 0;
  n = sscanf(s, "%d-%d-%d%c%d:%d:%d", &year, &month, &day, &sep, &h, &m, &sec);
  if (n < 3) return 0;
  memset(&tm, 0, sizeof tm);
  tm.tm_year = year - 1900; tm.tm_mon = month - 1; tm.tm_mday = day;
  tm.tm_hour = h; tm.tm_min = m; tm.tm_sec = sec;
  t = timegm(&tm);
  if (t < 0) return 0;
  { const char *p = strchr(s, '.');
    if (p) { int k = 0; p++; while (*p >= '0' && *p <= '9' && k < 3) { frac = frac * 10 + (*p - '0'); p++; k++; }
             while (k < 3) { frac *= 10; k++; } } }
  return (long long)t * 1000 + frac;
}

// See the note in js.h. It came from addons.c, where it was the reader of the
// manifest "id", when the second consumer appeared (TMDB's localized title).
int js_text_root(const char *body_text, const char *key2, char *dst, size_t size) {
  return js_text_root_em(body_text, NULL, key2, dst, size);
}

// See the note in js.h. It was born when the same defect as the manifest "id"
// appeared ONE LEVEL DOWN: each catalog's "name" was read with js_text
// over the object's range, and Bingecat writes `extra` BEFORE `name` — the
// row came out named "Skip", "Genre" or "Search", which are the names of the
// EXTRAS (skip is Stremio's pagination one). That label is what made the report
// in issue #24 look like "a catalog that only answers with a parameter".
int js_text_root_em(const char *ini, const char *end_pos, const char *key2,
                     char *dst, size_t size) {
  const char *p;
  size_t nKey;
  int prof = 0;
  if (!ini || !key2 || !dst || size == 0) return 0;
  dst[0] = 0;
  nKey = strlen(key2);
  p = strchr(ini, '{');
  if (!p || (end_pos && p >= end_pos)) return 0;
  for (; *p && (!end_pos || p < end_pos); p++) {
    if (*p == '"') {
      const char *ini2 = p + 1;
      const char *q = ini2;
      while (*q && *q != '"') q += (*q == '\\' && q[1]) ? 2 : 1;
      if (!*q) return 0;   // a reply cut in the middle of a text
      if (prof == 1 && (size_t)(q - ini2) == nKey &&
          !strncmp(ini2, key2, nKey)) {
        const char *v = q + 1;
        while (*v == ' ' || *v == ':' || *v == '\n' || *v == '\t' || *v == '\r') v++;
        // A non-string value (number, null, object) returns 0 instead of a half
        // reading: the caller decides what to do about the absence.
        if (*v != '"') return 0;
        { size_t k = 0;
          for (v++; *v && *v != '"' && k + 1 < size; v++) {
            if (*v == '\\' && v[1]) {
              v++;
              // Same policy as js_text: \uXXXX becomes UTF-8 (escapeU).
              if (*v == 'u') { int u = escapeU(v + 1, dst, &k, size); v += u; continue; }
              if (*v == 'n' || *v == 't' || *v == 'r') { dst[k++] = ' '; continue; }
              if (*v == '/') { dst[k++] = '/'; continue; }
            }
            dst[k++] = *v;
          }
          dst[k] = 0;
          return k > 0; }
      }
      p = *q ? q : q - 1;
      continue;
    }
    if (*p == '{' || *p == '[') prof++;
    else if (*p == '}' || *p == ']') { prof--; if (prof <= 0) break; }
  }
  return 0;
}
