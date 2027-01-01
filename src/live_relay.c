// See live_relay.h: long and winding playlists of channels, made short and plain for the TV.
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "live_relay.h"
#include "net.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define LISTS      24          // playlists of one channel: its qualities and its sounds
#define CHANNELS   4           // the one that plays and the last ones asked for
#define LIST_MAX   1500000L    // characters in a playlist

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
int live_relay_asked(void) { return 0; }
#else
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif

typedef struct {
  char word[20], headers[1200];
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
int live_relay_asked(void) { int n; pthread_mutex_lock(&lock); n = came; pthread_mutex_unlock(&lock); return n; }

static char *fetch(const char *url, const char *headers, int seconds, int *status, char *final, unsigned size) {
  const char *list[12];
  char copy[1200], *ctx = NULL;
  int n = 0;
  snprintf(copy, sizeof copy, "%s", headers);
  for (char *l = strtok_r(copy, "\n", &ctx); l && n < 11; l = strtok_r(NULL, "\n", &ctx)) list[n++] = l;
  list[n] = NULL;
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
// What the TV asked for: playlist `i` of the channel called `word`. free() it.
static char *listFor(const char *word, int i) {
  char *url = NULL, *text = NULL, *out = NULL, final[4096], headers[1200];
  int st = 0;
  pthread_mutex_lock(&lock);
  for (int k = 0; k < CHANNELS; k++) {
    Channel *c = &channel[k];
    if (!c->word[0] || strcmp(c->word, word) || i < 0 || i >= c->n) continue;
    if (!i && c->first) { out = strdup(c->first); pthread_mutex_unlock(&lock); return out; }
    url = strdup(c->at[i]); snprintf(headers, sizeof headers, "%s", c->headers);
  }
  pthread_mutex_unlock(&lock);
  if (!url) return NULL;
  for (int turns = 0; turns < 2 && !out; turns++) {
    text = fetch(url, headers, 6, &st, final, sizeof final);
    if (isList(text) && st >= 200 && st < 300) out = live_relay_plain(text, final[0] ? final : url, refuse, NULL);
    free(text);
    if (st >= 400 && st < 500) break;
  }
  free(url);
  if (!out) { printf("[relay] playlist %d did not come (HTTP %d)\n", i, st); fflush(stdout); }
  pthread_mutex_lock(&lock);
  for (int k = 0; k < CHANNELS; k++) {
    Channel *c = &channel[k];
    if (strcmp(c->word, word) || i >= c->n) continue;
    if (out) { free(c->last[i]); c->last[i] = strdup(out); }
    else if (c->last[i]) { out = c->last[i]; c->last[i] = NULL; }      // once: a dead channel has to look dead
  }
  pthread_mutex_unlock(&lock);
  return out;
}
static void *guest(void *u) {
  const int fd = (int)(size_t)u;
  struct timeval ten = { 10, 0 };
  char ask[4096], word[20] = "", *body = NULL;
  int n = 0, i = -1, head;
  setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &ten, sizeof ten);
  setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &ten, sizeof ten);
  ask[0] = 0;
  while (n < (int)sizeof ask - 1 && !strstr(ask, "\r\n\r\n")) {
    ssize_t k = recv(fd, ask + n, sizeof ask - 1 - (size_t)n, 0);
    if (k <= 0) break;
    n += (int)k; ask[n] = 0;
  }
  head = is(ask, "HEAD ");
  { // What the TV's player does with our address is known from here alone: its first visits are logged.
    const char *ua = strcasestr(ask, "\r\nUser-Agent:");
    int k;
    pthread_mutex_lock(&lock); k = ++came; pthread_mutex_unlock(&lock);
    if (k <= 12) { printf("[relay] visit %d: %.4s%s, %.60s\n", k, n ? ask : "none", strcasestr(ask, "\r\nRange:") ? " a range" : "", ua ? strndupa(ua + 13, strcspn(ua + 13, "\r")) : "no name"); fflush(stdout); } }
  if (strstr(ask, "\r\n\r\n") && (head || is(ask, "GET ")) && sscanf(strchr(ask, ' '), " /%19[a-z0-9]/%d.m3u8", word, &i) == 2) body = listFor(word, i);
  say(fd, body ? "200 OK" : "404 Not Found", body ? "application/vnd.apple.mpegurl" : "text/plain", body ? body : "", head);
  free(body);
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

int live_relay_look(const char *url, const char *headers, const char *file, LiveLook *l) {
  char *text, *plain = NULL;
  int st = 0, ok;
  Channel c;
  memset(l, 0, sizeof *l);
  pthread_mutex_lock(&lock); came = 0; pthread_mutex_unlock(&lock);
  text = fetch(url, headers, 8, &st, l->final, sizeof l->final);
  if (!text || !st || st >= 400) {
    printf("[relay] the channel's server says %d\n", st); fflush(stdout);
    free(text); l->final[0] = 0;
    return !st;                             // no answer in time is not a no
  }
  if (!l->final[0]) snprintf(l->final, sizeof l->final, "%s", url);
  if (!isList(text)) { free(text); l->final[0] = 0; return 1; }
  memset(&c, 0, sizeof c);
  snprintf(c.headers, sizeof c.headers, "%s", headers);
  ok = addList(&c, l->final) == 0 && newWord(c.word);
  if (ok && isMain(text)) { plain = live_relay_plain(text, l->final, addList, &c); c.first = plain; ok = plain != NULL; }
  printf("[relay] %s playlist, %d characters in its address%s, %d lists%s\n", isMain(text) ? "main" : "single", (int)strlen(l->final),
         strcmp(l->final, url) ? " after a redirect" : "", c.n, ok ? "" : ": not for us");
  fflush(stdout);
  if (file) onDisk(file, text, l->final, l);
  free(text);
  pthread_mutex_lock(&lock);
  if (ok && listening()) {
    Channel *old = &channel[0];
    for (int i = 1; i < CHANNELS; i++) if (channel[i].used < old->used) old = &channel[i];
    forget(old);
    c.used = ++turn;
    *old = c;
    snprintf(l->relay, sizeof l->relay, "http://127.0.0.1:%d/%s/0.m3u8", port, c.word);
  } else forget(&c);
  pthread_mutex_unlock(&lock);
  return 1;
}
#endif
