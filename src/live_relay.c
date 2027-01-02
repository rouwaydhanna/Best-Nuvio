// See live_relay.h: long and winding playlists of channels, made short and plain for the TV.
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "live_relay.h"
#include "net.h"
#include "nord.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define LISTS      24          // playlists of one channel: its qualities and its sounds
#define CHANNELS   8           // the one that plays and the last ones asked for
#define LIST_MAX   1500000L    // characters in a playlist
#define PIECES     16384u      // of what comes through the app whole: what its lists named last. A long film has thousands

// ---------------------------------------------------------------- the text
typedef struct { char *p; size_t n, max; int bad; } Out;
static void put(Out *o, const char *s, size_t k) {
  if (o->bad) return;
  if (o->n + k + 1 > o->max) {
    size_t m = (o->n + k + 1) * 2;
    char *q = realloc(o->p, m);
    if (!q) { o->bad = 1; return; }
    o->p = q; o->max = m;
  }
  memcpy(o->p + o->n, s, k); o->n += k; o->p[o->n] = 0;
}
// `at` as it reads on a page that came from `base`.
static void whole(const char *base, const char *at, size_t n, Out *o) {
  const char *host = strstr(base, "://"), *path, *end;
  size_t scheme, i;
  for (i = 0; i < n && (at[i] | 32) >= 'a' && (at[i] | 32) <= 'z'; i++) {}
  if ((i && i + 2 < n && !strncmp(at + i, "://", 3)) || !host) { put(o, at, n); return; }
  scheme = (size_t)(host - base) + 1; host += 3;
  path = host + strcspn(host, "/?#");
  end = path + strcspn(path, "?#");
  if (n > 1 && at[0] == '/' && at[1] == '/') { put(o, base, scheme); put(o, at, n); return; }
  if (n && at[0] == '/') { put(o, base, (size_t)(path - base)); put(o, at, n); return; }
  if (n && at[0] == '?') { put(o, base, (size_t)(end - base)); put(o, at, n); return; }
  while (end > path && end[-1] != '/') end--;
  while (n >= 2 && at[0] == '.' && (at[1] == '/' || (at[1] == '.' && (n == 2 || at[2] == '/')))) {
    if (at[1] == '/') { at += 2; n -= 2; continue; }
    if (end > path + 1) { end--; while (end > path && end[-1] != '/') end--; }
    { size_t k = n > 2 ? 3 : 2; at += k; n -= k; }
  }
  put(o, base, (size_t)(end - base));
  if (end == path) put(o, "/", 1);
  put(o, at, n);
}
static int is(const char *l, const char *tag) { return !strncmp(l, tag, strlen(tag)); }
static const char *find(const char *l, size_t n, const char *name) {   // ",NAME=", in this line
  const size_t k = strlen(name);
  int quoted = 0;
  for (size_t i = 1; i + k < n; i++) {
    if (l[i] == '"') quoted = !quoted;
    if (!quoted && (l[i - 1] == ',' || l[i - 1] == ':' || l[i - 1] == ' ') && !strncmp(l + i, name, k) && l[i + k] == '=') return l + i;
  }
  return NULL;
}
static size_t attrLen(const char *a, const char *end) {
  const char *p = memchr(a, '=', (size_t)(end - a));
  if (!p) return 0;
  p++;
  if (p < end && *p == '"') { p++; while (p < end && *p != '"') p++; if (p < end) p++; }
  else while (p < end && *p != ',') p++;
  return (size_t)(p - a);
}
static void without(char *l, const char *name) {
  const char *a;
  while ((a = find(l, strlen(l), name)) != NULL) {
    size_t k = attrLen(a, l + strlen(l));
    char *at = l + (a - l);
    if (!k) return;
    if (at[k] == ',') k++;
    else if (at > l && at[-1] == ',') { at--; k++; }
    memmove(at, at + k, strlen(at + k) + 1);
  }
}
static int isMain(const char *t) { return strstr(t, "#EXT-X-STREAM-INF") != NULL; }

// What goes: subtitles (the group of them killed the TV's player on trailers already, see
// trailer_apple.c), pictures for winding, and the parts of a piece that is still being made.
static int goes(const char *l, int mainList) {
  if (mainList) return is(l, "#EXT-X-I-FRAME-STREAM-INF") || is(l, "#EXT-X-CONTENT-STEERING") || is(l, "#EXT-X-SESSION") ||
                       (is(l, "#EXT-X-MEDIA:") && !strstr(l, "TYPE=AUDIO"));
  return is(l, "#EXT-X-PART") || is(l, "#EXT-X-PRELOAD-HINT") || is(l, "#EXT-X-RENDITION-REPORT") || is(l, "#EXT-X-SERVER-CONTROL") ||
         is(l, "#EXT-X-DATERANGE") || (l[0] == '#' && !is(l, "#EXT"));
}
char *live_relay_plain(const char *text, const char *base, int (*add)(void *, const char *), void *who) {
  const int m = isMain(text);
  Out o = { 0 };
  if (!strncmp(text, "\xEF\xBB\xBF", 3)) text += 3;
  while (*text && !o.bad) {
    size_t n = strcspn(text, "\n"), k = n;
    char *l;
    while (k && (text[k - 1] == '\r' || text[k - 1] == ' ')) k--;
    l = strndup(text, k);
    text += n + (text[n] == '\n');
    if (!l) { o.bad = 1; break; }
    if (!k || goes(l, m)) { free(l); continue; }
    if (l[0] != '#') {
      if (!m || !add) { whole(base, l, k, &o); put(&o, "\n", 1); }
      else {
        Out a = { 0 }; int i;
        whole(base, l, k, &a);
        i = a.p && !a.bad ? add(who, a.p) : -1;
        if (i >= 0) { char t[32]; put(&o, t, (size_t)snprintf(t, sizeof t, "%d.m3u8\n", i)); }
        else o.bad = 1;                     // a quality without its address is no playlist
        free(a.p);
      }
    } else {
      const char *u, *end;
      size_t uri;
      if (m) { without(l, "SUBTITLES"); without(l, "CLOSED-CAPTIONS"); without(l, "PATHWAY-ID"); without(l, "STABLE-VARIANT-ID"); without(l, "STABLE-RENDITION-ID"); }
      k = strlen(l); end = l + k;
      u = find(l, k, "URI"); uri = u ? attrLen(u, end) : 0;
      if (uri > 6 && u[4] == '"') {
        Out a = { 0 };
        put(&o, l, (size_t)(u - l) + 5);
        whole(base, u + 5, uri - 6, &a);
        if (m && add && is(l, "#EXT-X-MEDIA:")) {
          int i = a.p && !a.bad ? add(who, a.p) : -1;
          char t[32];
          if (i < 0) o.bad = 1; else put(&o, t, (size_t)snprintf(t, sizeof t, "%d.m3u8", i));
        } else if (a.p) put(&o, a.p, a.n);
        free(a.p);
        put(&o, u + uri - 1, (size_t)(end - (u + uri - 1)));
      } else put(&o, l, k);
      put(&o, "\n", 1);
    }
    free(l);
  }
  if (o.bad) { free(o.p); return NULL; }
  return o.p;
}

#ifdef __EMSCRIPTEN__     // a page in a browser cannot listen for anybody
int live_relay_look(const char *url, const char *headers, const char *file, LiveLook *l) { (void)url; (void)headers; (void)file; memset(l, 0, sizeof *l); return 1; }
int live_relay_abroad(const char *url, const char *headers, const char *country, LiveLook *l) { (void)url; (void)headers; (void)country; memset(l, 0, sizeof *l); return 0; }
int live_relay_was_shut(const char *url) { (void)url; return 0; }
int live_relay_asked(void) { return 0; }
int live_relay_way(const char *url, const char *headers, char *dst, unsigned size) { (void)headers; snprintf(dst, size, "%s", url); return 1; }
void live_relay_ask(char *dst, unsigned size) { if (size) dst[0] = 0; }
#else
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>
#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif

typedef struct { unsigned hash; char *url; } Piece;
typedef struct {
  char word[20], headers[1200];
  char land[3];                             // the country it is fetched through, "" = ours
  int all;                                  // its pieces come through here as well, the way everything of the app goes
  Piece *piece; unsigned nPiece;            // from abroad: PIECES of them in a ring, and how many there were ever
  char *at[LISTS];                          // where each playlist really is
  char *last[LISTS];                        // and how it read, for a server that misses a beat
  char *first;                              // the one that was read on the way, until the TV asks
  int n; unsigned used;
} Channel;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static Channel channel[CHANNELS];
static unsigned turn;
static int port, guests;                    // 0 = nobody listens yet
static int came;                            // playlists the TV asked for since the last look
static int passed;                          // and pieces from abroad
int live_relay_asked(void) { int n; pthread_mutex_lock(&lock); n = came; pthread_mutex_unlock(&lock); return n; }

static void linesOf(char *headers, const char *list[12]) {     // cuts `headers` up
  char *ctx = NULL;
  int n = 0;
  for (char *l = strtok_r(headers, "\n", &ctx); l && n < 11; l = strtok_r(NULL, "\n", &ctx)) list[n++] = l;
  list[n] = NULL;
}
static char *fetch(const char *url, const char *headers, int seconds, int *status, char *final, unsigned size) {
  const char *list[12];
  char copy[1200];
  snprintf(copy, sizeof copy, "%s", headers);
  linesOf(copy, list);
  return net_download_page(url, seconds, list, LIST_MAX, status, final, size);
}
static int isList(const char *t) { return t && !strncmp(t + (strncmp(t, "\xEF\xBB\xBF", 3) ? 0 : 3), "#EXTM3U", 7); }

static int addList(void *who, const char *url) {
  Channel *c = who;
  for (int i = 0; i < c->n; i++) if (!strcmp(c->at[i], url)) return i;
  if (c->n >= LISTS || !(c->at[c->n] = strdup(url))) return -1;
  return c->n++;
}
static void forget(Channel *c) {
  for (int i = 0; i < LISTS; i++) { free(c->at[i]); free(c->last[i]); }
  free(c->first);
  for (unsigned i = 0; c->piece && i < PIECES; i++) free(c->piece[i].url);
  free(c->piece);
  memset(c, 0, sizeof *c);
}
static int refuse(void *who, const char *url) { (void)who; (void)url; return -1; }

static void say(int fd, const char *status, const char *type, const char *body, int headOnly) {
  char head[240];
  size_t all = strlen(body), done = 0;
  int n = snprintf(head, sizeof head, "HTTP/1.1 %s\r\nContent-Type: %s\r\nContent-Length: %zu\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n", status, type, all);
  if (send(fd, head, (size_t)n, MSG_NOSIGNAL) != n) return;
  while (!headOnly && done < all) {
    ssize_t k = send(fd, body + done, all - done, MSG_NOSIGNAL);
    if (k <= 0) return;
    done += (size_t)k;
  }
}
// --- pieces from abroad: numbers of ours instead of their addresses
static unsigned pieceNo(Channel *c, const char *url, size_t n) {       // with the lock
  unsigned h = 2166136261u, lo = c->nPiece > PIECES ? c->nPiece - PIECES : 0;
  Piece *p;
  for (size_t i = 0; i < n; i++) h = (h ^ (unsigned char)url[i]) * 16777619u;
  // The same address keeps its number: the TV has to know the pieces of the last list again.
  for (unsigned i = c->nPiece; i-- > lo;) {
    p = &c->piece[i % PIECES];
    if (p->hash == h && p->url && !strncmp(p->url, url, n) && !p->url[n]) return i;
  }
  p = &c->piece[c->nPiece % PIECES];
  free(p->url);
  p->url = strndup(url, n); p->hash = h;
  return c->nPiece++;
}
static void ending(const char *url, size_t n, char *dst, size_t size) {   // "ts"; the TV may go by it
  size_t e = 0, k;
  while (e < n && url[e] != '?' && url[e] != '#') e++;
  for (k = e; k && url[k - 1] != '.' && url[k - 1] != '/'; k--) {}
  snprintf(dst, size, "bin");
  if (!k || url[k - 1] != '.' || e - k < 1 || e - k >= size) return;
  for (size_t i = k; i < e; i++) if (!((url[i] | 32) >= 'a' && (url[i] | 32) <= 'z') && !(url[i] >= '0' && url[i] <= '9')) return;
  snprintf(dst, size, "%.*s", (int)(e - k), url + k);
}
// A list of pieces with whole addresses (live_relay_plain), as the TV gets it. Frees `text`.
static char *piecesHere(Channel *c, char *text) {                      // with the lock
  Out o = { 0 };
  if (!c->piece && !(c->piece = calloc(PIECES, sizeof *c->piece))) { free(text); return NULL; }
  for (const char *s = text; *s && !o.bad;) {
    size_t n = strcspn(s, "\n"), from = 0, len = n;
    char t[40], e[8];
    if (s[0] == '#') {
      const char *u = find(s, n, "URI");
      size_t k = u ? attrLen(u, s + n) : 0;
      if (k > 6 && u[4] == '"') { from = (size_t)(u - s) + 5; len = k - 6; } else len = 0;
    }
    if (len && !strncmp(s + from, "http", 4)) {
      put(&o, s, from);
      ending(s + from, len, e, sizeof e);
      put(&o, t, (size_t)snprintf(t, sizeof t, "p%u.%s", pieceNo(c, s + from, len), e));
      put(&o, s + from + len, n - from - len);
    } else put(&o, s, n);
    put(&o, "\n", 1);
    s += n + (s[n] == '\n');
  }
  free(text);
  if (o.bad) { free(o.p); return NULL; }
  return o.p;
}
typedef struct { int fd, head, told, ranged, all, list, odd, gone; long long from, to, sent, end; const char *type; NetStream r; } Pass;
static int sendAll(int fd, const char *d, size_t n) {
  while (n) { ssize_t k = send(fd, d, n, MSG_NOSIGNAL); if (k <= 0) return 0; d += k; n -= (size_t)k; }
  return 1;
}
// A playlist under another name has to be rewritten, and the kinds we can't rewrite must not
// reach the TV: it would go to the addresses in them by itself.
static int looksLike(const char *d, size_t n) {      // 1 = a playlist we know, 2 = one we don't
  char s[400];
  const char *t = s;
  snprintf(s, sizeof s, "%.*s", n < sizeof s - 1 ? (int)n : (int)sizeof s - 1, d);
  if (!strncmp(t, "\xEF\xBB\xBF", 3)) t += 3;
  while (*t == ' ' || *t == '\n' || *t == '\r' || *t == '\t') t++;
  if (!strncmp(t, "#EXTM3U", 7)) return 1;
  return strcasestr(t, "<MPD") || strcasestr(t, "<SmoothStreaming") || !strncasecmp(t, "<asx", 4) || !strncasecmp(t, "<smil", 5) ||
         !strncasecmp(t, "[playlist]", 10) || !strncasecmp(t, "[reference]", 11) ? 2 : 0;
}
static int passOn(void *u, const char *d, size_t n) {
  Pass *p = u;
  if (!p->told) {
    char h[420], len[60] = "", part[100] = "";
    const long long end = p->to > 0 && p->to < p->r.total ? p->to : p->r.total;
    // Without the size a piece that breaks off looks whole, so it is told whenever it is known.
    if (p->ranged && end < 0) { if (!p->all || p->from) return 0; p->ranged = 0; }   // a channel without an end
    if (p->all && !p->from) { const int k = looksLike(d, n); p->list = k == 1; p->odd = k == 2; if (k) return 0; }
    p->told = 1; p->end = end;
    if (p->all && p->r.type[0] && !strcmp(p->type, "application/octet-stream")) p->type = p->r.type;
    if (end >= 0) snprintf(len, sizeof len, "Content-Length: %lld\r\n", end - p->from);
    if (p->ranged) snprintf(part, sizeof part, "Content-Range: bytes %lld-%lld/%lld\r\n", p->from, end - 1, p->r.total);
    snprintf(h, sizeof h, "HTTP/1.1 %s\r\nContent-Type: %s\r\n%s%s%sCache-Control: no-store\r\nConnection: close\r\n\r\n",
             p->ranged ? "206 Partial Content" : "200 OK", p->type, len, part, p->all ? "Accept-Ranges: bytes\r\n" : "");
    if (!sendAll(p->fd, h, strlen(h)) || p->head) { p->gone = 1; return 0; }
  }
  if (!sendAll(p->fd, d, n)) { p->gone = 1; return 0; }
  p->sent += (long long)n;
  return 1;
}
static long long nowMs(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (long long)t.tv_sec * 1000 + t.tv_nsec / 1000000; }
static char *listFor(const char *word, int i);
// A film is one connection for hours: one that breaks off goes on where it was, also when Nord
// is away for a moment. The TV never hears of it.
static void rest(Pass *p, const char *url, const char **list) {
  const long long total = p->r.total;
  long long since = nowMs(), had = p->sent;
  while (p->told && !p->gone && p->end >= 0 && p->from + p->sent < p->end && nowMs() - since < 90000) {
    if (p->sent > had) { had = p->sent; since = nowMs(); }
    usleep(nowMs() - since < 1000 ? 100000 : 1000000);
    net_stream(url, list, p->from + p->sent, p->to, 10000, passOn, NULL, p, &p->r, NULL, 0);
    if (p->r.total >= 0 && p->r.total != total) break;         // it is another file now
    if (p->r.status >= 400 && p->r.status < 500 && p->r.status != 429) break;
  }
}
static void piece(int fd, const char *word, unsigned no, const char *ask, int head) {
  const char *list[12], *range = strcasestr(ask, "\r\nRange:");
  char *url = NULL, headers[1200], land[3] = "", e[8];
  long long from = 0, to = -1, t0 = nowMs();
  struct timeval minute = { 60, 0 };        // a TV that has enough for now stops taking
  Pass p = { .fd = fd, .head = head };
  int k, via = 0;
  pthread_mutex_lock(&lock);
  for (int i = 0; i < CHANNELS; i++) {
    Channel *c = &channel[i];
    if (!c->word[0] || strcmp(c->word, word) || !c->piece || no >= c->nPiece || c->nPiece - no > PIECES) continue;
    if (c->piece[no % PIECES].url) url = strdup(c->piece[no % PIECES].url);
    snprintf(headers, sizeof headers, "%s", c->headers); snprintf(land, sizeof land, "%s", c->land); p.all = c->all; c->used = ++turn;
  }
  k = url ? ++passed : 0;
  pthread_mutex_unlock(&lock);
  if (!url) { say(fd, "404 Not Found", "text/plain", "", head); return; }
  linesOf(headers, list);
  if (range && sscanf(range + 8, " bytes=%lld-%lld", &from, &to) >= 1 && from >= 0) p.ranged = 1;
  else from = 0;
  ending(url, strlen(url), e, sizeof e);
  p.type = !strcasecmp(e, "ts") ? "video/mp2t" : !strncasecmp(e, "m4", 2) || !strncasecmp(e, "mp4", 3) ? "video/mp4" : !strcasecmp(e, "aac") ? "audio/aac" : "application/octet-stream";
  p.from = from; p.to = p.ranged && to >= from ? to + 1 : 0;
  if (p.all) minute.tv_sec = 900;           // a film on pause
  setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &minute, sizeof minute);
  for (int turns = 0; turns < 3 && !p.told && !p.gone && (!land[0] || nord_through(land)); turns++) {
    net_stream(url, list, from, p.to, 8000, passOn, NULL, &p, &p.r, NULL, 0);
    via = net_via_status();
    if (p.told || p.list || p.odd || via == 407 || p.r.status == 404 || p.r.status == 410) break;
    if (!land[0]) { if (p.r.status) break; usleep(700000); continue; }
    if (!p.r.status || p.r.status == 403 || p.r.status == 451) nord_next(land);
  }
  if (land[0]) nord_direct();
  if (p.all && p.told) rest(&p, url, list);
  if (p.list) {
    char *t = listFor(word, 0);
    say(fd, t ? "200 OK" : "503 Service Unavailable", t ? "application/vnd.apple.mpegurl" : "text/plain", t ? t : "", head);
    free(t); free(url);
    return;
  }
  if (p.odd) { printf("[relay] a playlist of a kind that can't come through the app\n"); fflush(stdout); }
  if (!p.told) say(fd, p.r.status == 404 ? "404 Not Found" : "503 Service Unavailable", "text/plain", "", head);
  if (k <= 8 || !p.told) { printf("[relay] piece %d from %s: HTTP %d, the proxy %d, %lld KB in %lld ms\n", k, land[0] ? land : "here", p.r.status, via, p.told ? p.sent / 1024 : 0, nowMs() - t0); fflush(stdout); }
  free(url);
}
// What the TV asked for: playlist `i` of the channel called `word`. free() it.
static char *listFor(const char *word, int i) {
  char *url = NULL, *text = NULL, *out = NULL, final[4096], headers[1200], land[3] = "";
  int st = 0, all = 0;
  pthread_mutex_lock(&lock);
  for (int k = 0; k < CHANNELS; k++) {
    Channel *c = &channel[k];
    if (!c->word[0] || strcmp(c->word, word) || i < 0 || i >= c->n) continue;
    if (!i && c->first) { out = strdup(c->first); pthread_mutex_unlock(&lock); return out; }
    url = strdup(c->at[i]); snprintf(headers, sizeof headers, "%s", c->headers); snprintf(land, sizeof land, "%s", c->land); all = c->all; c->used = ++turn;
  }
  pthread_mutex_unlock(&lock);
  if (!url) return NULL;
  for (int turns = 0; turns < 2 && !out; turns++) {
    if (land[0] && !nord_through(land)) break;       // never the straight way: it is shut
    text = fetch(url, headers, land[0] ? 8 : 6, &st, final, sizeof final);
    if (all && isList(text) && isMain(text) && st >= 200 && st < 300) {       // nobody read it before the TV did
      pthread_mutex_lock(&lock);
      for (int k = 0; k < CHANNELS && !out; k++) if (!strcmp(channel[k].word, word)) out = live_relay_plain(text, final[0] ? final : url, addList, &channel[k]);
      pthread_mutex_unlock(&lock);
    } else if (isList(text) && st >= 200 && st < 300) out = live_relay_plain(text, final[0] ? final : url, refuse, NULL);
    free(text);
    if (land[0] && !out && (!st || st == 403 || st == 451)) { nord_next(land); continue; }
    if (st >= 400 && st < 500) break;
  }
  if (land[0]) nord_direct();
  free(url);
  if (!out) { printf("[relay] playlist %d did not come (HTTP %d)\n", i, st); fflush(stdout); }
  pthread_mutex_lock(&lock);
  for (int k = 0; k < CHANNELS; k++) {
    Channel *c = &channel[k];
    if (strcmp(c->word, word) || i >= c->n) continue;
    if (out && (land[0] || all) && !isMain(out)) out = piecesHere(c, out);
    if (out) { free(c->last[i]); c->last[i] = strdup(out); }
    else if (c->last[i]) { out = c->last[i]; c->last[i] = NULL; }      // once: a dead channel has to look dead
  }
  pthread_mutex_unlock(&lock);
  return out;
}
// --- what the plugin service asks for. To us: "METHOD SECONDS MAX URL", the headers, an empty
// line, the body. Back: "STATUS CUT FINAL", the headers, an empty line, the body.
static char askWord[20];
static void answer(int fd, const char *ask, int got) {
  const char *l = strcasestr(ask, "\r\nContent-Length:"), *from = strstr(ask, "\r\n\r\n") + 4, *list[41];
  const long size = l ? atol(l + 17) : 0;
  size_t n = (size_t)(got - (from - ask));
  char word[20] = "", method[8], *all, *url, *head, *body, *ctx = NULL;
  int seconds = 0, k = 0, ok;
  long max = 0;
  NetAnswer a = { 0 };
  sscanf(ask, "POST /%19[a-z0-9]/ask ", word);
  pthread_mutex_lock(&lock); ok = askWord[0] && !strcmp(word, askWord); pthread_mutex_unlock(&lock);
  if (!ok || size < 8 || size > 1200000 || !(all = malloc((size_t)size + 1))) { say(fd, "403 Forbidden", "text/plain", "", 0); return; }
  if (n > (size_t)size) n = (size_t)size;
  memcpy(all, from, n);
  while (n < (size_t)size) { ssize_t r = recv(fd, all + n, (size_t)size - n, 0); if (r <= 0) break; n += (size_t)r; }
  all[n] = 0;
  body = strstr(all, "\n\n");
  if (n != (size_t)size || !body) { free(all); say(fd, "400 Bad Request", "text/plain", "", 0); return; }
  *body = 0; body += 2;
  head = strchr(all, '\n'); if (head) *head++ = 0;
  if (sscanf(all, "%7[A-Z] %d %ld", method, &seconds, &max) == 3 && (url = strstr(all, "http")) != NULL) {
    for (char *h = head ? strtok_r(head, "\n", &ctx) : NULL; h && k < 40; h = strtok_r(NULL, "\n", &ctx)) list[k++] = h;
    list[k] = NULL;
    ok = net_ask(method, url, seconds > 60 ? 60 : seconds, list, body, n - (size_t)(body - all), max > 0 && max < 5242880 ? (size_t)max : 1048576, &a);
  } else ok = 0;
  if (!ok) say(fd, "502 Bad Gateway", "text/plain", "", 0);
  else {
    char h[4400], t[200];
    const int m = snprintf(h, sizeof h, "%d %d %s\n", a.status, a.cut, a.final);
    const size_t nh = a.headers ? strlen(a.headers) : 0;
    snprintf(t, sizeof t, "HTTP/1.1 200 OK\r\nContent-Type: application/octet-stream\r\nContent-Length: %zu\r\nConnection: close\r\n\r\n", (size_t)m + nh + 1 + a.n);
    if (sendAll(fd, t, strlen(t)) && sendAll(fd, h, (size_t)m) && sendAll(fd, a.headers ? a.headers : "", nh) && sendAll(fd, "\n", 1)) sendAll(fd, a.body ? a.body : "", a.n);
  }
  free(a.headers); free(a.body); free(all);
}
static void *guest(void *u) {
  const int fd = (int)(size_t)u;
  struct timeval ten = { 10, 0 };
  char ask[4096], word[20] = "", *body = NULL;
  int n = 0, i = -1, head;
  unsigned no;
  setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &ten, sizeof ten);
  setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &ten, sizeof ten);
  ask[0] = 0;
  while (n < (int)sizeof ask - 1 && !strstr(ask, "\r\n\r\n")) {
    ssize_t k = recv(fd, ask + n, sizeof ask - 1 - (size_t)n, 0);
    if (k <= 0) break;
    n += (int)k; ask[n] = 0;
  }
  head = is(ask, "HEAD ");
  if (is(ask, "POST ") && strstr(ask, "\r\n\r\n")) { answer(fd, ask, n); goto out; }
  if (strstr(ask, "\r\n\r\n") && (head || is(ask, "GET ")) && sscanf(strchr(ask, ' '), " /%19[a-z0-9]/p%u.", word, &no) == 2) { piece(fd, word, no, ask, head); goto out; }
  { // What the TV's player does with our address is known from here alone: its first visits are logged.
    const char *ua = strcasestr(ask, "\r\nUser-Agent:");
    int k;
    pthread_mutex_lock(&lock); k = ++came; pthread_mutex_unlock(&lock);
    if (k <= 12) { printf("[relay] visit %d: %.4s%s, %.60s\n", k, n ? ask : "none", strcasestr(ask, "\r\nRange:") ? " a range" : "", ua ? strndupa(ua + 13, strcspn(ua + 13, "\r")) : "no name"); fflush(stdout); } }
  if (strstr(ask, "\r\n\r\n") && (head || is(ask, "GET ")) && sscanf(strchr(ask, ' '), " /%19[a-z0-9]/%d.m3u8", word, &i) == 2) body = listFor(word, i);
  say(fd, body ? "200 OK" : "404 Not Found", body ? "application/vnd.apple.mpegurl" : "text/plain", body ? body : "", head);
  free(body);
out:
  shutdown(fd, SHUT_WR);
  close(fd);
  pthread_mutex_lock(&lock); guests--; pthread_mutex_unlock(&lock);
  return NULL;
}
static void *door(void *u) {
  const int at = (int)(size_t)u;
  for (;;) {
    int fd = accept(at, NULL, NULL), room;
    pthread_t t;
    if (fd < 0) { if (errno != EINTR) usleep(100000); continue; }
    fcntl(fd, F_SETFD, FD_CLOEXEC);
    pthread_mutex_lock(&lock); room = guests < 16; if (room) guests++; pthread_mutex_unlock(&lock);
    if (room && !pthread_create(&t, NULL, guest, (void *)(size_t)fd)) { pthread_detach(t); continue; }
    if (room) { pthread_mutex_lock(&lock); guests--; pthread_mutex_unlock(&lock); }
    close(fd);
  }
  return NULL;
}
static int listening(void) {                // with the lock; only this machine can come in
  struct sockaddr_in a;
  socklen_t len = sizeof a;
  pthread_t t;
  int fd;
  if (port) return 1;
  fd = socket(AF_INET, SOCK_STREAM, 0);
  if (fd < 0) return 0;
  fcntl(fd, F_SETFD, FD_CLOEXEC);
  memset(&a, 0, sizeof a);
  a.sin_family = AF_INET; a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  if (bind(fd, (struct sockaddr *)&a, sizeof a) || listen(fd, 16) || getsockname(fd, (struct sockaddr *)&a, &len) ||
      pthread_create(&t, NULL, door, (void *)(size_t)fd)) {
    printf("[relay] cannot listen: %s\n", strerror(errno)); fflush(stdout);
    close(fd);
    return 0;
  }
  pthread_detach(t);
  port = ntohs(a.sin_port);
  return 1;
}
static int newWord(char *dst) {             // nobody else on the TV can guess a channel's login
  static const char of[] = "abcdefghijklmnopqrstuvwxyz012345";
  unsigned char r[16];
  int fd = open("/dev/urandom", O_RDONLY), ok;
  if (fd < 0) return 0;
  ok = read(fd, r, sizeof r) == (ssize_t)sizeof r;
  close(fd);
  for (size_t i = 0; i < sizeof r; i++) dst[i] = of[r[i] & 31];
  dst[sizeof r] = 0;
  return ok;
}
static void onDisk(const char *file, const char *text, const char *final, LiveLook *l) {
  char *t = isMain(text) ? live_relay_plain(text, final, NULL, NULL) : NULL;
  FILE *f;
  int ok;
  if (isMain(text) && !t) return;
  if (!(f = fopen(file, "w"))) { free(t); return; }
  // A list of pieces has to be read again and again, which a file is not: one that leads to it.
  ok = t ? fputs(t, f) >= 0 : fprintf(f, "#EXTM3U\n#EXT-X-STREAM-INF:BANDWIDTH=4000000\n%s\n", final) > 0;
  if (!fclose(f) && ok) snprintf(l->file, sizeof l->file, "file://%s", file);
  free(t);
}

static void letIn(Channel *c, int ok, LiveLook *l) {       // gives it an address here, or forgets it
  pthread_mutex_lock(&lock);
  if (ok && listening()) {
    Channel *old = &channel[0];
    for (int i = 1; i < CHANNELS; i++) if (channel[i].used < old->used) old = &channel[i];
    forget(old);
    c->used = ++turn;
    *old = *c;
    snprintf(l->relay, sizeof l->relay, "http://127.0.0.1:%d/%s/0.m3u8", port, c->word);
  } else forget(c);
  pthread_mutex_unlock(&lock);
}
// WHO TURNED US AWAY. Kept until the app closes, no longer: a server may open again, or we move.
static char shutHost[24][80];
static int nShut;
static void hostIn(const char *url, char *dst, size_t size) {
  const char *h = strstr(url, "://");
  h = h ? h + 3 : url;
  snprintf(dst, size, "%.*s", (int)strcspn(h, "/?#"), h);
}
int live_relay_was_shut(const char *url) {
  char h[80];
  int r = 0;
  hostIn(url, h, sizeof h);
  pthread_mutex_lock(&lock);
  for (int i = 0; i < 24 && !r; i++) r = h[0] && !strcmp(shutHost[i], h);
  pthread_mutex_unlock(&lock);
  return r;
}
static void shutKeep(const char *url, int yes) {
  char h[80];
  if (live_relay_was_shut(url) == yes) return;
  hostIn(url, h, sizeof h);
  pthread_mutex_lock(&lock);
  if (yes) snprintf(shutHost[nShut++ % 24], sizeof shutHost[0], "%s", h);
  else for (int i = 0; i < 24; i++) if (!strcmp(shutHost[i], h)) shutHost[i][0] = 0;
  pthread_mutex_unlock(&lock);
}
int live_relay_look(const char *url, const char *headers, const char *file, LiveLook *l) {
  char *text, *plain = NULL;
  int st = 0, ok;
  Channel c;
  memset(l, 0, sizeof *l);
  pthread_mutex_lock(&lock); came = passed = 0; pthread_mutex_unlock(&lock);
  text = fetch(url, headers, 8, &st, l->final, sizeof l->final);
  if (!text || !st || st >= 400) {
    printf("[relay] the channel's server says %d\n", st); fflush(stdout);
    free(text); l->final[0] = 0; l->shut = st == 403 || st == 451;
    if (l->shut) shutKeep(url, 1);
    return !st;                             // no answer in time is not a no
  }
  if (!l->final[0]) snprintf(l->final, sizeof l->final, "%s", url);
  if (!isList(text)) { free(text); l->final[0] = 0; return 1; }
  memset(&c, 0, sizeof c);
  snprintf(c.headers, sizeof c.headers, "%s", headers);
  c.all = nord_all_on();
  ok = addList(&c, l->final) == 0 && newWord(c.word);
  if (ok && isMain(text)) { plain = live_relay_plain(text, l->final, addList, &c); c.first = plain; ok = plain != NULL; }
  printf("[relay] %s playlist, %d characters in its address%s, %d lists%s\n", isMain(text) ? "main" : "single", (int)strlen(l->final),
         strcmp(l->final, url) ? " after a redirect" : "", c.n, ok ? "" : ": not for us");
  fflush(stdout);
  if (file && !c.all) onDisk(file, text, l->final, l);     // whole addresses in it: the TV would go there by itself
  free(text);
  letIn(&c, ok, l);
  return 1;
}

static int ours(const char *url) { return net_is_home(url) == 2; }
int live_relay_way(const char *url, const char *headers, char *dst, unsigned size) {
  const char *path, *dot;
  char e[8], word[20] = "";
  int at = 0, list;
  Channel c, *k = NULL;
  LiveLook l;
  if (!nord_all_on() || ours(url)) { snprintf(dst, size, "%s", url); return 1; }
  if (size) dst[0] = 0;
  if (strncasecmp(url, "http://", 7) && strncasecmp(url, "https://", 8)) return 0;     // a list on the disk, or rtmp: past the app
  path = strstr(url, "://") + 3; path += strcspn(path, "/?#");
  dot = strcasestr(path, ".m3u8");
  list = dot && dot < path + strcspn(path, "?#");
  ending(url, strlen(url), e, sizeof e);
  if (!headers) headers = "";
  pthread_mutex_lock(&lock);
  for (int i = 0; i < CHANNELS; i++) {                          // loaded again: the address it had
    k = &channel[i];
    if (k->word[0] && k->all && k->n && !strcmp(k->at[0], url) && !strcmp(k->headers, headers)) { snprintf(word, sizeof word, "%s", k->word); k->used = ++turn; at = port; break; }
  }
  pthread_mutex_unlock(&lock);
  if (!at) {
    memset(&c, 0, sizeof c); memset(&l, 0, sizeof l);
    c.all = 1;
    snprintf(c.headers, sizeof c.headers, "%s", headers);
    letIn(&c, addList(&c, url) == 0 && (c.piece = calloc(PIECES, sizeof *c.piece)) && newWord(c.word) && pieceNo(&c, url, strlen(url)) == 0, &l);
    if (sscanf(l.relay, "http://127.0.0.1:%d/%19[a-z0-9]/", &at, word) != 2) return 0;
  }
  return (unsigned)(list ? snprintf(dst, size, "http://127.0.0.1:%d/%s/0.m3u8", at, word)
                         : snprintf(dst, size, "http://127.0.0.1:%d/%s/p0.%s", at, word, e)) < size;
}
void live_relay_ask(char *dst, unsigned size) {
  if (size) dst[0] = 0;
  if (!nord_all_on()) return;
  pthread_mutex_lock(&lock);
  if (listening() && (askWord[0] || newWord(askWord))) snprintf(dst, size, "http://127.0.0.1:%d/%s/ask", port, askWord);
  pthread_mutex_unlock(&lock);
}

// The public lists have the BBC as DASH, which the TV doesn't take from here. The same channel
// is there as HLS too, under one of these names (iptv-org's uk_bbc.m3u, and older lists).
static int namesOf(const char *url, char name[2][2048]) {
  static const char *const as[2] = { "pc_hd_abr_v2.m3u8", "iptv_hd_abr_v1.m3u8" };
  const char *host = strstr(url, "://vs-cmaf-"), *pips = strstr(url, "/i=urn:bbc:pips:service:"), *last = pips ? strchr(pips + 1, '/') : NULL;
  if (!host || !last || host > pips || !strstr(last, ".mpd")) { snprintf(name[0], sizeof name[0], "%s", url); return 1; }
  host += 11;
  for (int i = 0; i < 2; i++) snprintf(name[i], sizeof name[i], "https://vs-hls-%.*s/%s", (int)(last - host), host, as[i]);
  return 2;
}
int live_relay_abroad(const char *url, const char *headers, const char *country, LiveLook *l) {
  const long long t0 = nowMs();
  char name[2][2048], *text = NULL;
  Channel c;
  int st = 0, via = 0, ok = 0, n = namesOf(url, name);
  memset(l, 0, sizeof *l);
  l->shut = 1;
  if (!nord_has(country)) return 0;
  // Another server when this one does not do: the channels know some of them for what they are.
  for (int server = 0; server < 3 && !ok && nowMs() - t0 < 14000 && nord_through(country); server++) {
    for (int i = 0; i < n && !ok; i++) {
      free(text);
      text = fetch(name[i], headers, 8, &st, l->final, sizeof l->final);
      if (!l->final[0]) snprintf(l->final, sizeof l->final, "%s", name[i]);
      via = net_via_status();
      ok = isList(text) && st >= 200 && st < 300;
      if (!st || via >= 400) break;
    }
    printf("[relay] through %s, server %d: the proxy says %d, the channel %d, %lld ms%s\n", country, server + 1, via, st, nowMs() - t0, ok ? "" : st == 200 ? ", no playlist" : "");
    if (ok || via == 407 || (st >= 400 && st != 403 && st != 451)) break;
    nord_next(country);
  }
  nord_direct();
  fflush(stdout);
  if (ok) {
    memset(&c, 0, sizeof c);
    snprintf(c.headers, sizeof c.headers, "%s", headers); snprintf(c.land, sizeof c.land, "%s", country);
    ok = addList(&c, l->final) == 0 && newWord(c.word);
    if (ok && isMain(text)) ok = (c.first = live_relay_plain(text, l->final, addList, &c)) != NULL;
    letIn(&c, ok, l);
  }
  if (!ok) shutKeep(url, 0);                // next time it is asked itself first again
  free(text);
  l->final[0] = 0;                          // where it is does not help the TV: it is shut from here
  l->abroad = ok = l->relay[0] != 0;
  if (ok) l->shut = 0;
  return ok;
}
#endif
