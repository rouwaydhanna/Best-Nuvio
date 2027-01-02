#define _GNU_SOURCE   // memmem
#include "live_guide.h"
#include "net.h"
#include "data.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <unistd.h>
#include <pthread.h>
#include <stdatomic.h>
#include <zlib.h>
#ifdef __linux__
#include <sys/resource.h>
#endif

#define AHEAD_S     (48 * 3600)
#define OLD_S       (8 * 3600)
#define PROGS_MAX   400000
#define ELEMENT_MAX (96 * 1024)
#define XML_MAX     (400LL << 20)
#define FILE_BIN    "live-guide.bin"
#define FILE_TEXT   "live-guide-text.txt"
#define MAGIC       0x31474c52u          // RLG1

typedef struct { LiveKey key; int first, n; } Entry;
struct LiveGuide { int early; Entry *ent; int nEnt; LiveProg *prog; int nProg; char *text; unsigned used; long long at; unsigned sources; };
typedef struct { unsigned magic, size; int nEnt, nProg; unsigned used, sources; long long at; } Head;

static void freeGuide(LiveGuide *g) { if (g) { free(g->ent); free(g->prog); free(g->text); free(g); } }
static unsigned long long fnv(const char *s, unsigned long long h) { for (; *s; s++) h = (h ^ (unsigned char)*s) * 1099511628211ULL; return h; }
#define FNV0 1469598103934665603ULL

// ------------------------------------------------------------- whose programs they are

// A name or an id of ours, and the channel it belongs to. Several channels may answer to one.
typedef struct { unsigned long long h; int chan, next; } Word;
typedef struct { unsigned long long id; int chan[6]; int n; } Known;     // a channel of the guide

typedef struct {
  const LiveList *l;
  Word *word; int nWord, roomWord; int *bucket; unsigned mask;
  Known *known; int nKnown, roomKnown;
  unsigned long long lastId; int last, lastOf;   // the last one that was looked for, found or not
  unsigned char *owned;                  // by our channel: which source gave it its programs, +1
  LiveProg *prog; int *of; int nProg, roomProg;
  char *text; unsigned used, room;
  unsigned recent[4096];
  FILE *out; unsigned outAt;
  time_t now;
  int source, country;
  volatile int *cancel;
  char *buf; size_t len, size;
  long long seen;
  z_stream z; int gz, dead;
} Reading;

static void addWord(Reading *r, unsigned long long h, int chan) {
  unsigned b = (unsigned)(h ^ (h >> 29)) & r->mask;
  if (r->nWord >= r->roomWord) return;
  for (int i = r->bucket[b]; i >= 0; i = r->word[i].next) if (r->word[i].h == h && r->word[i].chan == chan) return;
  r->word[r->nWord] = (Word){ h, chan, r->bucket[b] };
  r->bucket[b] = r->nWord++;
}
static unsigned long long nameWord(const char *land, const char *key) { return fnv(key, fnv("|", fnv(land, fnv("n", FNV0)))); }
static unsigned long long idWord(const char *id) {
  unsigned long long h = fnv("i", FNV0);
  for (; *id && *id != '@'; id++) h = (h ^ (unsigned char)tolower((unsigned char)*id)) * 1099511628211ULL;
  return h;
}
// "[SVT1HD].SVT1.HD.se" and "BBC.One.uk" have the name inside.
static void nameOfId(const char *id, char *key, unsigned size, char land[3]) {
  char t[200];
  char *dot, *at;
  const char *p = id;
  if (*p == '[') { const char *e = strchr(p, ']'); if (e) { p = e + 1; while (*p == '.') p++; } }
  snprintf(t, sizeof t, "%s", p);
  if ((at = strchr(t, '@'))) *at = 0;
  dot = strrchr(t, '.');
  land[0] = 0;
  if (dot && strlen(dot + 1) == 2 && live_country_of_code(dot + 1) >= 0) { snprintf(land, 3, "%s", live_country_code(live_country_of_code(dot + 1))); *dot = 0; }
  for (char *c = t; *c; c++) if (*c == '.' || *c == '_') *c = ' ';
  live_name_key(t, key, size);
}
static int ready(Reading *r, const LiveList *l) {
  unsigned size = 1024;
  memset(r, 0, sizeof *r);
  r->l = l;
  while (size < (unsigned)l->n * 4) size *= 2;
  r->roomWord = l->n * 7 + 8; r->mask = size - 1; r->roomKnown = 512;
  r->word = malloc(sizeof *r->word * (size_t)r->roomWord); r->bucket = malloc(sizeof(int) * size);
  r->known = malloc(sizeof *r->known * (size_t)r->roomKnown);
  r->owned = calloc((size_t)l->n + 1, 1);
  r->roomProg = 8192; r->prog = malloc(sizeof *r->prog * (size_t)r->roomProg); r->of = malloc(sizeof(int) * (size_t)r->roomProg);
  r->room = 1u << 18; r->text = malloc(r->room); r->used = 1;
  r->size = ELEMENT_MAX * 3; r->buf = malloc(r->size);
  if (!r->word || !r->bucket || !r->known || !r->owned || !r->prog || !r->of || !r->text || !r->buf) return 0;
  r->text[0] = 0;
  for (unsigned i = 0; i < size; i++) r->bucket[i] = -1;
  for (int i = 0; i < l->n; i++) {
    const LiveChan *c = &l->chan[i];
    const char *gid = LIVE_TEXT(l, c->gid), *url = LIVE_TEXT(l, c->hint), *plu;
    int land = l->group[c->group].country;
    const char *code = land >= 0 ? live_country_code(land) : "?";
    char key[200], in[3];
    live_name_key(LIVE_TEXT(l, c->name), key, sizeof key);
    if (key[0]) { addWord(r, nameWord(code, key), i); addWord(r, nameWord("*", key), i); }
    { const char *name = LIVE_TEXT(l, c->name), *bar = strchr(name, '/');      // "SVT Barn/SVT24": either one
      if (bar && bar - name >= 3 && strlen(bar + 1) >= 3) { live_name_key(bar + 1, key, sizeof key); addWord(r, nameWord(code, key), i); } }
    if (gid[0]) {
      addWord(r, idWord(gid), i);
      nameOfId(gid, key, sizeof key, in);
      if (key[0]) { addWord(r, nameWord(code, key), i); addWord(r, nameWord("*", key), i); }
    }
    // Pluto's own guide calls a channel by the number in its address.
    if ((plu = strstr(url, "/plu-")) || (plu = strstr(url, "/channel/"))) {
      char id[40];
      snprintf(id, sizeof id, "%.24s", plu + (plu[1] == 'p' ? 5 : 9));
      if (strspn(id, "0123456789abcdef") == 24) addWord(r, idWord(id), i);
    }
  }
  return 1;
}
static void finished(Reading *r) {
  free(r->word); free(r->bucket); free(r->known); free(r->owned); free(r->buf);
  if (r->gz == 1) inflateEnd(&r->z);
}

// ------------------------------------------------------------- the file, as it arrives

static void plainText(const char *s, size_t n, char *dst, size_t size) {
  size_t w = 0;
  for (const char *e = s + n; s < e && w < size - 1; ) {
    if (*s == '&') {
      static const struct { const char *e; char c; } E[] = { { "&amp;", '&' }, { "&lt;", '<' }, { "&gt;", '>' }, { "&quot;", '"' }, { "&apos;", '\'' } };
      unsigned i;
      for (i = 0; i < 5; i++) { size_t l = strlen(E[i].e); if ((size_t)(e - s) >= l && !strncmp(s, E[i].e, l)) { dst[w++] = E[i].c; s += l; break; } }
      if (i < 5) continue;
      if (e - s > 3 && s[1] == '#') {
        int hex = s[2] == 'x' || s[2] == 'X';
        char *end;
        unsigned long c = strtoul(s + 2 + hex, &end, hex ? 16 : 10);
        if (end < e && *end == ';' && c > 31 && c < 0x10000 && w + 4 < size) {
          if (c < 0x80) dst[w++] = (char)c;
          else if (c < 0x800) { dst[w++] = (char)(0xC0 | c >> 6); dst[w++] = (char)(0x80 | (c & 63)); }
          else { dst[w++] = (char)(0xE0 | c >> 12); dst[w++] = (char)(0x80 | (c >> 6 & 63)); dst[w++] = (char)(0x80 | (c & 63)); }
          s = end + 1; continue;
        }
      }
    }
    if ((unsigned char)*s <= ' ') { if (w && dst[w - 1] != ' ') dst[w++] = ' '; s++; continue; }
    dst[w++] = *s++;
  }
  while (w && dst[w - 1] == ' ') w--;
  // Cut by the size: never half a letter.
  if (w == size - 1) { while (w && ((unsigned char)dst[w - 1] & 0xC0) == 0x80) w--; if (w && (unsigned char)dst[w - 1] >= 0xC0) w--; }
  dst[w] = 0;
}
static int attrOf(const char *s, const char *end, const char *name, char *dst, size_t size) {
  size_t l = strlen(name);
  for (const char *p = s; p + l + 2 < end; p++)
    if (*p == ' ' && !strncmp(p + 1, name, l) && p[1 + l] == '=') {
      const char q = p[2 + l], *v = p + 3 + l, *e = memchr(v, q, (size_t)(end - v));
      if (!e) return 0;
      plainText(v, (size_t)(e - v), dst, size);
      return 1;
    }
  dst[0] = 0;
  return 0;
}
// The next <name ...>text</name> from *p on: its text. Moves *p behind it.
static int inner(const char **p, const char *end, const char *name, const char **text, size_t *n) {
  char open[24], shut[24];
  size_t lo = (size_t)snprintf(open, sizeof open, "<%s", name), ls = (size_t)snprintf(shut, sizeof shut, "</%s>", name);
  for (const char *s = *p; (s = memmem(s, (size_t)(end - s), open, lo)); s += lo) {
    const char *g, *e;
    if (s + lo >= end || (s[lo] != '>' && s[lo] != ' ')) continue;
    if (!(g = memchr(s, '>', (size_t)(end - s)))) return 0;
    if (g[-1] == '/') continue;
    if (!(e = memmem(g, (size_t)(end - g), shut, ls))) return 0;
    *text = g + 1; *n = (size_t)(e - g - 1); *p = e + ls;
    return 1;
  }
  return 0;
}
static long days(int y, int m, int d) {
  y -= m <= 2;
  long era = (y >= 0 ? y : y - 399) / 400;
  unsigned yoe = (unsigned)(y - era * 400), doy = (153u * (unsigned)(m + (m > 2 ? -3 : 9)) + 2) / 5 + (unsigned)d - 1, doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + (long)doe - 719468;
}
static long long when(const char *s) {     // "20270101055400 +0100"
  int v[6], len[6] = { 4, 2, 2, 2, 2, 2 };
  long long t;
  for (int i = 0; i < 6; i++) {
    v[i] = 0;
    for (int k = 0; k < len[i]; k++) { if (!isdigit((unsigned char)*s)) { if (i < 5) return 0; break; } v[i] = v[i] * 10 + *s++ - '0'; }
  }
  t = days(v[0], v[1], v[2]) * 86400LL + v[3] * 3600 + v[4] * 60 + v[5];
  while (*s == ' ') s++;
  if ((*s == '+' || *s == '-') && strlen(s) >= 5) {
    int off = ((s[1] - '0') * 10 + s[2] - '0') * 3600 + ((s[3] - '0') * 10 + s[4] - '0') * 60;
    t -= *s == '+' ? off : -off;
  }
  return t;
}

static void match(Reading *r, unsigned long long h, Known *k) {
  for (int i = r->bucket[(unsigned)(h ^ (h >> 29)) & r->mask]; i >= 0; i = r->word[i].next) {
    int c = r->word[i].chan, j;
    if (r->word[i].h != h || r->owned[c]) continue;
    for (j = 0; j < k->n && k->chan[j] != c; j++) {}
    if (j == k->n && k->n < 6) { k->chan[k->n++] = c; r->owned[c] = (unsigned char)(r->source + 1); }
  }
}
// Public guides shorten names, and some put the country in: "BBC One N West HD", "SkySp F1",
// "NRK1 Norway (NO,nb-NO)". What the name is when that is written out, "" = the same.
static void longName(const char *name, int country, char *dst, size_t size) {
  static const char *const UK[][2] = {
    { " lon ", " " }, { " yorks ", " yorkshire " }, { " n west ", " north west " }, { " s west ", " south west " }, { " s east ", " south east " },
    { " e mid ", " east midlands " }, { " wm ", " west midlands " }, { " ni ", " northern ireland " }, { " scot ", " scotland " }, { " wal ", " wales " },
    { " ci ", " channel islands " }, { " sth ", " south " }, { " ne and c ", " north east cumbria " }, { " rb ", " red button " },
    { " sky sp ", " sky sports " }, { " fball ", " football " }, { " pl ", " premier league " }, { " main ev ", " main event " }, { " u and ", " u " } };
  char t[310], p[300], land[60];
  const char *o = strstr(name, " (");
  size_t w = 0, n = o && o > name ? (size_t)(o - name) : strlen(name);
  dst[0] = 0;
  t[w++] = ' ';
  for (size_t i = 0; i < n && w < sizeof p - 3; i++) {       // "EastHD" is two words
    if (i && isupper((unsigned char)name[i]) && islower((unsigned char)name[i - 1])) t[w++] = ' ';
    t[w++] = name[i];
  }
  t[w] = 0;
  live_plain(t, p, sizeof p);
  snprintf(t, sizeof t, " %s ", p);
  snprintf(land, sizeof land, " %s ", country >= 0 ? live_country_name(country) : "?");
  for (char *c = land; *c; c++) *c = (char)tolower((unsigned char)*c);
  w = strlen(t); n = strlen(land);
  if (w > n + 1 && !strcmp(t + w - n, land)) t[w - n + 1] = 0;
  if (country >= 0 && !strcmp(live_country_code(country), "UK"))
    for (unsigned i = 0; i < sizeof UK / sizeof UK[0]; i++) {
      char *at = strstr(t, UK[i][0]);
      size_t from = strlen(UK[i][0]), to = strlen(UK[i][1]);
      if (!at || strlen(t) - from + to >= sizeof t) continue;
      memmove(at + to, at + from, strlen(at + from) + 1);
      memcpy(at, UK[i][1], to);
    }
  snprintf(dst, size, "%s", t);
}
static void matchKey(Reading *r, const char *key, Known *k) {
  if (!key[0]) return;
  if (r->country >= 0) { match(r, nameWord(live_country_code(r->country), key), k); match(r, nameWord("?", key), k); }
  else match(r, nameWord("*", key), k);
}
static void matchName(Reading *r, const char *name, Known *k) {
  char key[200], other[200], t[310];
  live_name_key(name, key, sizeof key);
  matchKey(r, key, k);
  if (k->n) return;
  longName(name, r->country, t, sizeof t);
  live_name_key(t, other, sizeof other);
  if (strcmp(other, key)) matchKey(r, other, k);
}
static void channel(Reading *r, const char *s, const char *end) {
  char id[200], key[200], name[200], land[3];
  const char *g = memchr(s, '>', (size_t)(end - s)), *p = s, *t;
  size_t n;
  Known k;
  if (!g || !attrOf(s, g, "id", id, sizeof id) || !id[0]) return;
  memset(&k, 0, sizeof k);
  k.id = fnv(id, FNV0);
  match(r, idWord(id), &k);
  while (inner(&p, end, "display-name", &t, &n)) {
    char *a = name;
    plainText(t, n, name, sizeof name);
    if (*a == '[') { char *e = strchr(a, ']'); if (e && e[1]) a = e + 1; }
    matchName(r, a, &k);
    // "SVTB/SVT24 HD" is two channels that share a place.
    { char *bar = strchr(a, '/');
      if (bar && bar - a >= 3 && strlen(bar + 1) >= 3) { *bar = 0; matchName(r, a, &k); matchName(r, bar + 1, &k); } }
  }
  nameOfId(id, key, sizeof key, land);
  if (key[0] && (r->country < 0 || !land[0] || live_country_of_code(land) == r->country)) matchName(r, key, &k);
  if (!k.n) return;
  if (r->nKnown == r->roomKnown) { Known *m = realloc(r->known, sizeof *m * (size_t)(r->roomKnown * 2)); if (!m) return; r->known = m; r->roomKnown *= 2; }
  r->known[r->nKnown++] = k;
}
static int knownBy(Reading *r, unsigned long long id) {
  // A few hundred at the most, and the programs come channel by channel.
  if (r->lastId == id && r->lastOf == r->nKnown) return r->last;
  r->lastId = id; r->lastOf = r->nKnown; r->last = -1;
  for (int i = 0; i < r->nKnown; i++) if (r->known[i].id == id) { r->last = i; break; }
  return r->last;
}
static unsigned keepText(Reading *r, const char *s) {
  size_t n = strlen(s) + 1;
  unsigned long long h = fnv(s, FNV0);
  unsigned *at = &r->recent[(h ^ (h >> 31)) & 4095];
  if (n == 1) return 0;
  if (*at && !strcmp(r->text + *at, s)) return *at;
  if (r->used + n > r->room) { char *m = realloc(r->text, r->room * 2); if (!m) return 0; r->text = m; r->room *= 2; }
  memcpy(r->text + r->used, s, n);
  *at = r->used; r->used += (unsigned)n;
  return *at;
}
static void episode(const char *t, size_t n, const char *tag, LiveProg *p) {
  char s[60];
  int a = 0, b = 0;
  plainText(t, n, s, sizeof s);
  if (strstr(tag, "xmltv_ns")) {          // counts from 0: "3.11.0/1"
    const char *d = strchr(s, '.');
    if (isdigit((unsigned char)s[0])) a = atoi(s) + 1;
    if (d) { while (*++d == ' ') {} if (isdigit((unsigned char)*d)) b = atoi(d) + 1; }
  } else if (strstr(tag, "onscreen") || strstr(tag, "common")) {
    const char *q = strpbrk(s, "Ss"), *e;
    if (q && isdigit((unsigned char)q[1])) a = atoi(q + 1);
    e = strpbrk(s, "Ee");
    if (e && isdigit((unsigned char)e[1])) b = atoi(e + 1);
  }
  if (a > 0 && a < 200 && !p->season) p->season = (unsigned char)a;
  if (b > 0 && b < 5000 && !p->episode) p->episode = (unsigned short)b;
}
static void programme(Reading *r, const char *s, const char *end) {
  char id[200], time_[40], title[240], text[700];
  const char *g = memchr(s, '>', (size_t)(end - s)), *p, *t;
  size_t n;
  long long a, b;
  int k;
  LiveProg q;
  LiveCats cats = { 0 };
  if (!g || !attrOf(s, g, "channel", id, sizeof id) || (k = knownBy(r, fnv(id, FNV0))) < 0) return;
  if (!attrOf(s, g, "start", time_, sizeof time_) || !(a = when(time_))) return;
  if (!attrOf(s, g, "stop", time_, sizeof time_) || (b = when(time_)) <= a) return;
  if (b <= (long long)r->now || a > (long long)r->now + AHEAD_S || b - a > 24 * 3600) return;
  memset(&q, 0, sizeof q);
  q.start = (unsigned)a; q.stop = (unsigned)b;
  p = g;
  if (!inner(&p, end, "title", &t, &n)) return;
  plainText(t, n, title, sizeof title);
  if (!title[0]) return;
  q.title = keepText(r, title);
  p = g;
  if (inner(&p, end, "desc", &t, &n) && r->out) {
    plainText(t, n, text, sizeof text);
    if (text[0]) { q.text = r->outAt; r->outAt += (unsigned)fprintf(r->out, "%s\n", text); }
  }
  p = g;
  if (inner(&p, end, "date", &t, &n) && n >= 4) { int y = atoi(t); if (y > 1000000) y /= 10000; if (y > 1900 && y < 2100 && y != 1970) q.year = (unsigned short)y; }
  for (p = g; inner(&p, end, "category", &t, &n); ) { char c[80]; plainText(t, n, c, sizeof c); live_cat_add(&cats, c); }
  for (p = g; ; ) {
    const char *from = p, *tag;
    char head[120];
    if (!inner(&p, end, "episode-num", &t, &n)) break;
    tag = memmem(from, (size_t)(t - from), "<episode-num", 12);
    snprintf(head, sizeof head, "%.*s", tag ? (int)(t - tag) : 0, tag ? tag : "");
    episode(t, n, head, &q);
  }
  q.kind = (unsigned char)live_cat_kind(&cats);
  for (int i = 0; i < r->known[k].n; i++) {
    if (r->nProg == r->roomProg) {
      int room = r->roomProg * 2 > PROGS_MAX ? PROGS_MAX : r->roomProg * 2;
      LiveProg *m;
      int *o;
      if (room == r->roomProg) return;
      if (!(m = realloc(r->prog, sizeof *m * (size_t)room))) return;
      r->prog = m;
      if (!(o = realloc(r->of, sizeof *o * (size_t)room))) return;
      r->of = o; r->roomProg = room;
    }
    r->prog[r->nProg] = q; r->of[r->nProg++] = r->known[k].chan[i];
  }
}

// Whole elements out of what has come; the rest waits for more.
static void elements(Reading *r) {
  const char *s = r->buf, *end = r->buf + r->len;
  for (;;) {
    const char *o = s, *e;
    int prog;
    size_t shut;
    while (o < end && (o = memchr(o, '<', (size_t)(end - o)))) {
      if (end - o < 11) break;
      if (!strncmp(o, "<programme ", 11) || !strncmp(o, "<channel ", 9)) break;
      o++;
    }
    if (!o) { s = end; break; }
    s = o;
    if (end - o < 11) break;
    prog = o[1] == 'p';
    shut = prog ? 12 : 10;
    e = memmem(o, (size_t)(end - o), prog ? "</programme>" : "</channel>", shut);
    if (!e) {
      // One with nothing in it, or one too long to be real.
      if (end - o > ELEMENT_MAX) { s = o + 9; continue; }
      break;
    }
    if (prog) programme(r, o, e); else channel(r, o, e);
    s = e + shut;
  }
  r->len = (size_t)(end - s);
  memmove(r->buf, s, r->len);
}
static int takeXml(Reading *r, const char *d, size_t n) {
  r->seen += (long long)n;
  if (r->seen > XML_MAX) return 0;
  while (n) {
    size_t k = r->size - r->len;
    if (!k) { r->len = 0; k = r->size; }   // nothing of use in so much: start over
    if (k > n) k = n;
    memcpy(r->buf + r->len, d, k);
    r->len += k; d += k; n -= k;
    if (r->len > r->size / 2) elements(r);
  }
  return 1;
}
static int takeRaw(void *u, const char *d, size_t n) {
  Reading *r = u;
  static _Thread_local char x[65536];
  if (r->dead || (r->cancel && *r->cancel)) return 0;
  if (!r->seen && !r->gz) {
    if (n >= 2 && (unsigned char)d[0] == 0x1f && (unsigned char)d[1] == 0x8b) { memset(&r->z, 0, sizeof r->z); if (inflateInit2(&r->z, 31) != Z_OK) return 0; r->gz = 1; }
    else r->gz = 2;
  }
  if (r->gz == 2) return takeXml(r, d, n);
  r->z.next_in = (Bytef *)(size_t)d; r->z.avail_in = (uInt)n;
  while (r->z.avail_in) {
    int e;
    r->z.next_out = (Bytef *)x; r->z.avail_out = sizeof x;
    e = inflate(&r->z, Z_NO_FLUSH);
    if (e != Z_OK && e != Z_STREAM_END && e != Z_BUF_ERROR) { r->dead = 1; return 0; }
    if (!takeXml(r, x, sizeof x - r->z.avail_out)) return 0;
    if (e == Z_STREAM_END) { if (!r->z.avail_in) break; inflateReset(&r->z); }   // gzip files one behind the other
    else if (e == Z_BUF_ERROR) break;
  }
  return 1;
}
static void begin(Reading *r, int source, int country) {
  if (r->gz == 1) inflateEnd(&r->z);
  r->gz = r->dead = 0; r->seen = 0; r->len = 0; r->nKnown = 0; r->lastId = 0;
  r->source = source; r->country = country;
}
// Channels this source knew by name but had nothing for stay open for the next one.
static void endSource(Reading *r) {
  unsigned char *has = calloc((size_t)r->l->n + 1, 1);
  elements(r);
  if (!has) return;
  for (int i = 0; i < r->nProg; i++) has[r->of[i]] = 1;
  for (int i = 0; i < r->l->n; i++) if (r->owned[i] && !has[i]) r->owned[i] = 0;
  free(has);
}

static const LiveProg *sortProg; static const int *sortOf;
static pthread_mutex_t sortLock = PTHREAD_MUTEX_INITIALIZER;
static int byChannel(const void *a, const void *b) {
  int x = *(const int *)a, y = *(const int *)b;
  if (sortOf[x] != sortOf[y]) return sortOf[x] - sortOf[y];
  if (sortProg[x].start != sortProg[y].start) return sortProg[x].start < sortProg[y].start ? -1 : 1;
  return x - y;
}
static int byKey(const void *a, const void *b) { LiveKey x = ((const Entry *)a)->key, y = ((const Entry *)b)->key; return x < y ? -1 : x > y; }

static LiveGuide *made(Reading *r, int onTheWay) {
  LiveGuide *g = calloc(1, sizeof *g);
  int *order = malloc(sizeof(int) * (size_t)(r->nProg + 1)), last = -1;
  if (g) { g->prog = malloc(sizeof *g->prog * (size_t)(r->nProg + 1)); g->ent = malloc(sizeof *g->ent * (size_t)(r->l->n + 1)); }
  if (!g || !order || !g->prog || !g->ent) { free(order); freeGuide(g); return NULL; }
  for (int i = 0; i < r->nProg; i++) order[i] = i;
  pthread_mutex_lock(&sortLock);
  sortProg = r->prog; sortOf = r->of;
  qsort(order, (size_t)r->nProg, sizeof *order, byChannel);
  pthread_mutex_unlock(&sortLock);
  for (int i = 0; i < r->nProg; i++) {
    LiveProg p = r->prog[order[i]];
    int c = r->of[order[i]];
    Entry *e = g->nEnt ? &g->ent[g->nEnt - 1] : NULL;
    if (c != last) { last = c; e = &g->ent[g->nEnt++]; e->key = r->l->chan[c].key; e->first = g->nProg; e->n = 0; }
    else if (e->n) {                       // never two at once: the later one starts where the other stops
      LiveProg *b = &g->prog[g->nProg - 1];
      if (p.start <= b->start) continue;
      if (b->stop > p.start) b->stop = p.start;
    }
    g->prog[g->nProg++] = p; e->n++;
  }
  free(order);
  qsort(g->ent, (size_t)g->nEnt, sizeof *g->ent, byKey);
  g->used = r->used;
  if (!onTheWay) { g->text = r->text; r->text = NULL; }
  else if ((g->text = malloc(r->used))) memcpy(g->text, r->text, r->used);
  else { freeGuide(g); return NULL; }
  g->at = (long long)r->now;
  return g;
}

LiveGuide *live_guide_read(const LiveList *l, const char *const *files, const int *country, int n, time_t now) {
  Reading r;
  LiveGuide *g = NULL;
  char path[512], b[8192];
  size_t k;
  if (!ready(&r, l)) return NULL;
  r.now = now;
  if (data_path(path, sizeof path, FILE_TEXT) && (r.out = fopen(path, "wb"))) r.outAt = (unsigned)fprintf(r.out, "\n");
  for (int i = 0; i < n; i++) {
    FILE *f = fopen(files[i], "rb");
    begin(&r, i, country[i]);
    while (f && (k = fread(b, 1, sizeof b, f)) > 0) if (!takeRaw(&r, b, k)) break;
    if (f) fclose(f);
    endSource(&r);
  }
  if (r.out) fclose(r.out);
  g = made(&r, 0);
  finished(&r); free(r.prog); free(r.of); free(r.text);
  return g;
}

// ------------------------------------------------------------- the disk

static void store(const LiveGuide *g) {
  char path[512], tmp[540];
  Head h = { MAGIC, sizeof(LiveProg), g->nEnt, g->nProg, g->used, g->sources, g->at };
  FILE *f;
  int bad;
  if (!data_path(path, sizeof path, FILE_BIN)) return;
  snprintf(tmp, sizeof tmp, "%s.tmp", path);
  data_fs_lock();
  if ((f = fopen(tmp, "wb"))) {
    fwrite(&h, sizeof h, 1, f); fwrite(g->ent, sizeof *g->ent, (size_t)g->nEnt, f);
    fwrite(g->prog, sizeof *g->prog, (size_t)g->nProg, f); fwrite(g->text, 1, g->used, f);
    bad = ferror(f); bad |= fclose(f) != 0;
    if (bad) unlink(tmp); else rename(tmp, path);
    data_mark_dirty(1);
  }
  data_fs_free();
}
static LiveGuide *fetchStored(void) {
  char path[512];
  Head h;
  LiveGuide *g = NULL;
  FILE *f = data_path(path, sizeof path, FILE_BIN) ? fopen(path, "rb") : NULL;
  int ok = 0;
  if (!f) return NULL;
  if (fread(&h, sizeof h, 1, f) == 1 && h.magic == MAGIC && h.size == sizeof(LiveProg) && h.nEnt >= 0 && h.nEnt < 200000 &&
      h.nProg >= 0 && h.nProg <= PROGS_MAX && h.used && h.used < (256u << 20) && (g = calloc(1, sizeof *g))) {
    g->nEnt = h.nEnt; g->nProg = h.nProg; g->used = h.used; g->at = h.at; g->sources = h.sources;
    g->ent = malloc(sizeof *g->ent * (size_t)(h.nEnt + 1)); g->prog = malloc(sizeof *g->prog * (size_t)(h.nProg + 1)); g->text = malloc(h.used);
    ok = g->ent && g->prog && g->text && fread(g->ent, sizeof *g->ent, (size_t)h.nEnt, f) == (size_t)h.nEnt &&
         fread(g->prog, sizeof *g->prog, (size_t)h.nProg, f) == (size_t)h.nProg && fread(g->text, 1, h.used, f) == h.used;
    if (ok) {                              // whatever the file says, nothing outside is ever read
      g->text[h.used - 1] = 0;
      for (int i = 0; i < h.nEnt && ok; i++) ok = g->ent[i].first >= 0 && g->ent[i].n >= 0 && g->ent[i].first <= h.nProg - g->ent[i].n;
      for (int i = 0; i < h.nProg && ok; i++) ok = g->prog[i].title < h.used;
    }
  }
  fclose(f);
  if (!ok) { freeGuide(g); return NULL; }
  return g;
}

// ------------------------------------------------------------- the thread

static LiveGuide *guide;
static int *entOf, nEntOf, covered;        // by the channel's index: its entry, -1
static const LiveList *mappedList; static unsigned mappedSerial, serial;
static FILE *textFile;
static int on, readyNow;
static char own[768];
static unsigned tried; static time_t triedAt;

typedef struct { char url[900]; int country; } From;
#define FROM_MAX 128
static struct { LiveList *l; From from[FROM_MAX]; int n; unsigned sources; int disk, net, early; LiveGuide *out; } job;
// With many countries the whole takes minutes on a TV. Somebody without any guide gets what there
// is so far now and then; its texts are still in the file that is being written (`early`).
#ifndef EARLY_MS
#define EARLY_MS 6000u
#endif
static LiveGuide *_Atomic onTheWay;
#define FIRSTS 64
static LiveKey firstKey[FIRSTS]; static int nFirst;       // whose countries are read before the others
void live_guide_first(const LiveKey *k, int n) { nFirst = n < FIRSTS ? n : FIRSTS; if (nFirst > 0) memcpy(firstKey, k, sizeof *k * (size_t)nFirst); }
static atomic_int running, done;
static volatile int cancel;
static pthread_t thread;

static void useIt(LiveGuide *g, const LiveList *l) {
  free(entOf); entOf = NULL; nEntOf = 0; covered = 0;
  guide = g; mappedList = l; serial++;
  if (textFile) { fclose(textFile); textFile = NULL; }
  if (!g || !l || !(entOf = malloc(sizeof(int) * (size_t)(l->n + 1)))) return;
  nEntOf = l->n;
  for (int i = 0; i < l->n; i++) {
    Entry k = { l->chan[i].key, 0, 0 }, *e = bsearch(&k, g->ent, (size_t)g->nEnt, sizeof *g->ent, byKey);
    entOf[i] = e ? (int)(e - g->ent) : -1;
    covered += e != NULL;
  }
}
void live_guide_use(LiveGuide *g, const LiveList *l) { if (guide != g) freeGuide(guide); useIt(g, l); readyNow = 1; }

static unsigned msNow(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (unsigned)((unsigned long long)t.tv_sec * 1000ull + (unsigned long long)t.tv_nsec / 1000000ull); }
static int stopNow(void *u) { (void)u; return cancel; }
static void *work(void *u) {
  Reading r;
  char path[512] = "", tmp[540];
  int got = 0;
  unsigned handed = msNow();
  (void)u;
#ifdef __linux__
  setpriority(PRIO_PROCESS, 0, 12);
#endif
  if (job.disk) {
    job.out = fetchStored();
    atomic_store(&done, 1);
    return NULL;
  }
  if (!ready(&r, job.l)) { finished(&r); free(r.prog); free(r.of); free(r.text); atomic_store(&done, 1); return NULL; }
  r.now = time(NULL); r.cancel = &cancel;
  if (data_path(path, sizeof path, FILE_TEXT)) {
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    data_fs_lock(); r.out = fopen(tmp, "wb"); data_fs_free();
    if (r.out) r.outAt = (unsigned)fprintf(r.out, "\n");
  }
  for (int i = 0; i < job.n && !cancel; i++) {
    static const char *const head[] = { "Accept: */*", NULL };
    NetStream s = { 0 };
    int before = r.nProg, open = 0;
    unsigned since = msNow();
    for (int c = 0; c < job.l->n; c++) open += !r.owned[c] && (job.from[i].country < 0 || job.l->group[job.l->chan[c].group].country == job.from[i].country);
    if (!open) continue;                   // the ones before had all of them
    begin(&r, i, job.from[i].country);
    if (!net_stream(job.from[i].url, head, 0, 0, 30000, takeRaw, stopNow, &r, &s, NULL, 0) && !r.seen) continue;
    endSource(&r);
    got += r.nProg - before;
    if (job.early && got && !cancel && i < job.n - 1 && msNow() - handed > EARLY_MS) {
      LiveGuide *g, *old;
      if (r.out) fflush(r.out);
      if ((g = made(&r, 1))) { g->early = 1; g->sources = 0; old = atomic_exchange(&onTheWay, g); freeGuide(old); }
      handed = msNow();
    }
    printf("[live] guide %d of %d: %d program(s), %.1f MB read in %u ms\n", i + 1, job.n, r.nProg - before, (double)r.seen / 1e6, msNow() - since);
    fflush(stdout);
  }
  if (r.out) {
    int bad = ferror(r.out);
    data_fs_lock();
    bad |= fclose(r.out) != 0;
    if (got && !cancel && !bad) rename(tmp, path); else unlink(tmp);
    data_fs_free();
    if (bad) got = 0;
  }
  if (got && !cancel && (job.out = made(&r, 0))) { job.out->sources = job.sources; store(job.out); }
  finished(&r); free(r.prog); free(r.of); free(r.text);
  atomic_store(&done, 1);
  return NULL;
}
static int launch(void) {
  freeGuide(atomic_exchange(&onTheWay, NULL));
  cancel = 0; atomic_store(&done, 0); atomic_store(&running, 1);
  if (!pthread_create(&thread, NULL, work, NULL)) return 1;
  atomic_store(&running, 0); live_list_release(job.l); job.l = NULL;
  return 0;
}
static void from(const char *url, int country) {
  if (job.n >= FROM_MAX || !url[0]) return;
  for (int i = 0; i < job.n; i++) if (!strcmp(job.from[i].url, url)) return;
  snprintf(job.from[job.n].url, sizeof job.from[0].url, "%s", url);
  job.from[job.n++].country = country;
}
// Which guides the channels need, the surest first.
static void choose(const LiveList *l) {
  char u[900];
  job.n = 0;
  if (own[0]) from(own, -1);
  else {
    int only = getenv("NV_LIVE_ONE_GUIDE") != NULL;   // the walks: the list's own, and nothing from the net
    unsigned char pluto[256] = { 0 };
    for (int i = 0; i < l->n; i++) { const char *h = LIVE_TEXT(l, l->chan[i].hint); int c = l->group[l->chan[i].group].country; if (c >= 0 && c < 256 && (strstr(h, "/plu-") || strstr(h, "pluto.tv"))) pluto[c] = 1; }
    for (int k = -nFirst; k < l->nGroups; k++) {
      int at = k < 0 ? live_find(l, firstKey[k + nFirst]) : k, c;
      if (at < 0 || only) continue;
      c = l->group[k < 0 ? l->chan[at].group : at].country;
      if (c < 0) continue;
      if (pluto[c]) {
        char low[3] = { (char)tolower(live_country_code(c)[0]), (char)tolower(live_country_code(c)[1]), 0 };
        snprintf(u, sizeof u, "https://i.mjh.nz/PlutoTV/%s.xml.gz", !strcmp(low, "uk") ? "gb" : low); from(u, c);
      }
      if (live_country_guide(c)[0]) { snprintf(u, sizeof u, "https://epgshare01.online/epgshare01/epg_ripper_%s.xml.gz", live_country_guide(c)); from(u, c); }
    }
    for (int i = 0; i < live_sources(); i++) {
      const LiveSource *s = live_source(i);
      if (!strncmp(s->guide, "http", 4)) from(s->guide, -1);
      else if (s->kind == LS_LOGIN && live_login_guide(i, u, sizeof u)) from(u, -1);
    }
  }
  { unsigned long long h = 0; for (int i = 0; i < job.n; i++) h += fnv(job.from[i].url, FNV0); job.sources = (unsigned)(h ^ (h >> 32)); }
}

void live_guide_start(void) {
  if (on) return;
  on = 1; readyNow = 0; tried = 0;
}
void live_guide_stop(void) {
  if (!on) return;
  on = 0; cancel = 1; readyNow = 0;
  freeGuide(guide); useIt(NULL, NULL);
}
void live_guide_own(const char *url) { snprintf(own, sizeof own, "%s", url ? url : ""); }
void live_guide_pump(void) {
  const LiveList *l;
  if (atomic_load(&running)) {
    LiveGuide *g = atomic_exchange(&onTheWay, NULL);
    if (g && (!on || cancel)) freeGuide(g);
    else if (g) { freeGuide(guide); useIt(g, live_list()); mappedSerial = live_list_serial(); printf("[live] guide so far: %d program(s), %d channel(s)\n", g->nProg, covered); fflush(stdout); }
    if (!atomic_load(&done)) goto map;
    pthread_join(thread, NULL);
    atomic_store(&running, 0);
    live_list_release(job.l); job.l = NULL;
    if (!on || cancel) freeGuide(job.out);
    else if (job.out) {
      freeGuide(guide); useIt(job.out, live_list()); mappedSerial = live_list_serial();
      printf("[live] guide: %d program(s), %d of %d channel(s)\n", guide->nProg, covered, mappedList ? mappedList->n : 0);
      fflush(stdout);
    }
    if (job.disk) readyNow = 1;
    job.out = NULL;
  }
  if (!on) return;
  if (!readyNow) { memset(&job, 0, sizeof job); job.disk = 1; launch(); return; }
  l = live_list();
  if (l && l->n && (!triedAt || time(NULL) - triedAt > 60 || tried != live_list_serial())) {
    triedAt = time(NULL); tried = live_list_serial();
    memset(&job, 0, sizeof job);
    choose(l);
    job.early = !covered;
    // Old, or made for other channels.
    if (job.n && (!guide || job.sources != guide->sources || (long long)time(NULL) - guide->at > OLD_S)) {
      static time_t asked; static unsigned askedFor;
      if (askedFor != job.sources || time(NULL) - asked > 900) { asked = time(NULL); askedFor = job.sources; job.l = live_list_hold(); launch(); }
    }
  }
map:
  if (on && guide && mappedSerial != live_list_serial()) { mappedSerial = live_list_serial(); useIt(guide, live_list()); }
}
unsigned live_guide_serial(void) { return serial; }
int live_guide_ready(void) { return readyNow; }
int live_guide_busy(void) { return on && atomic_load(&running) && !job.disk; }
int live_guide_channels(void) { return covered; }

int live_progs(int chan, const LiveProg **first) {
  if (!guide || chan < 0 || chan >= nEntOf || entOf[chan] < 0) return 0;
  if (first) *first = &guide->prog[guide->ent[entOf[chan]].first];
  return guide->ent[entOf[chan]].n;
}
int live_prog_at(int chan, time_t t) {
  const LiveProg *p;
  int n = live_progs(chan, &p), a = 0, b = n;
  while (a < b) { int m = (a + b) / 2; if ((time_t)p[m].stop <= t) a = m + 1; else b = m; }
  return a < n && (time_t)p[a].start <= t ? a : -1;
}
const char *live_prog_title(const LiveProg *p) { return guide && p ? guide->text + p->title : ""; }
int live_prog_text(const LiveProg *p, char *dst, unsigned size) {
  char path[512];
  size_t n;
  dst[0] = 0;
  if (!p || !p->text) return 0;
  if (!textFile && !(textFile = data_path(path, sizeof path - 4, FILE_TEXT) ? fopen(guide->early ? strcat(path, ".tmp") : path, "rb") : NULL)) return 0;
  if (fseek(textFile, (long)p->text, SEEK_SET)) return 0;
  n = fread(dst, 1, size - 1, textFile);
  dst[n] = 0;
  dst[strcspn(dst, "\n")] = 0;
  return dst[0] != 0;
}
