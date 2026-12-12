#include "jsw.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void by(Jsw *w, const char *s, size_t n) {
  if (w->error || !s) return;
  if (w->n + n + 1 > w->cap) {
    size_t new2 = w->cap ? w->cap * 2 : 256;
    char *q;
    while (new2 < w->n + n + 1) new2 *= 2;
    q = (char *)realloc(w->p, new2);
    if (!q) { w->error = 1; return; }
    w->p = q;
    w->cap = new2;
  }
  memcpy(w->p + w->n, s, n);
  w->n += n;
  w->p[w->n] = 0;
}

static void pct(Jsw *w, char c) { by(w, &c, 1); }

// Called BEFORE every value: writes the comma that separates it from the previous one. It is the
// only comma in the file, and that is why it never ends up left over at the end of a list.
static void split(Jsw *w) {
  if (w->error) return;
  if (w->prof > 0 && w->prof <= JSW_PROF) {
    if (w->first[w->prof - 1]) w->first[w->prof - 1] = 0;
    else pct(w, ',');
  }
}

static void enter(Jsw *w, char opens) {
  split(w);
  pct(w, opens);
  if (w->prof >= JSW_PROF) { w->error = 1; return; }
  w->first[w->prof] = 1;
  w->prof++;
}

static void quitLevel(Jsw *w, char closes) {
  if (w->prof > 0) w->prof--;
  pct(w, closes);
}

void jsw_start(Jsw *w) {
  memset(w, 0, sizeof *w);
}

void jsw_free(Jsw *w) {
  free(w->p);
  memset(w, 0, sizeof *w);
}

const char *jsw_text_final(const Jsw *w) {
  return (w->error || !w->p) ? NULL : w->p;
}

void jsw_obj_ini(Jsw *w) { enter(w, '{'); }
void jsw_obj_end(Jsw *w) { quitLevel(w, '}'); }
void jsw_arr_ini(Jsw *w) { enter(w, '['); }
void jsw_arr_end(Jsw *w) { quitLevel(w, ']'); }

// The string itself, WITHOUT going through the separator. It exists because of a real
// defect: jsw_key separated and then called jsw_str, which separated again — and
// since the first separation had already consumed the "first of the level" mark, the
// second wrote a comma. The body came out as {,"a":1} and the server
// answered "Empty or invalid json", without saying where.
static void writeStr(Jsw *w, const char *s) {
  const unsigned char *p;
  pct(w, '"');
  for (p = (const unsigned char *)s; *p; p++) {
    switch (*p) {
      case '"':  by(w, "\\\"", 2); break;
      case '\\': by(w, "\\\\", 2); break;
      case '\n': by(w, "\\n", 2);  break;
      case '\r': by(w, "\\r", 2);  break;
      case '\t': by(w, "\\t", 2);  break;
      default:
        // A control character below 0x20 MUST become \u00XX; left raw, it makes the
        // document invalid and the server refuses the whole body. Above
        // 0x7F the byte passes raw: the content here is UTF-8, which is what JSON
        // expects, and escaping byte by byte would break the accents.
        if (*p < 0x20) {
          char u[7];
          snprintf(u, sizeof u, "\\u%04x", (unsigned)*p);
          by(w, u, 6);
        } else {
          pct(w, (char)*p);
        }
    }
  }
  pct(w, '"');
}

void jsw_str(Jsw *w, const char *s) {
  if (!s) { jsw_null(w); return; }
  split(w);
  writeStr(w, s);
}

// The key carries the level's comma; the value that comes after it does not carry another,
// and that is why the "first" mark is restored right afterwards.
void jsw_key(Jsw *w, const char *name_str) {
  split(w);
  writeStr(w, name_str ? name_str : "");
  pct(w, ':');
  if (w->prof > 0 && w->prof <= JSW_PROF) w->first[w->prof - 1] = 1;
}

void jsw_num(Jsw *w, double v) {
  char b[40];
  split(w);
  // %.17g reproduces the double exactly; plain %g rounds and a playback
  // progress comes back different from what was sent.
  snprintf(b, sizeof b, "%.17g", v);
  by(w, b, strlen(b));
}

void jsw_int(Jsw *w, long long v) {
  char b[32];
  split(w);
  snprintf(b, sizeof b, "%lld", v);
  by(w, b, strlen(b));
}

void jsw_bool(Jsw *w, int v) {
  split(w);
  if (v) by(w, "true", 4); else by(w, "false", 5);
}

void jsw_null(Jsw *w) {
  split(w);
  by(w, "null", 4);
}

void jsw_raw(Jsw *w, const char *json) {
  if (!json || !*json) { jsw_null(w); return; }
  split(w);
  by(w, json, strlen(json));
}

void jsw_cs(Jsw *w, const char *key2, const char *value) {
  jsw_key(w, key2);
  jsw_str(w, value);
}

void jsw_ci(Jsw *w, const char *key2, long long value) {
  jsw_key(w, key2);
  jsw_int(w, value);
}

void jsw_cb(Jsw *w, const char *key2, int value) {
  jsw_key(w, key2);
  jsw_bool(w, value);
}
