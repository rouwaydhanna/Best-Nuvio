// See phone_link.h: one page on the home network to paste a long text from a phone.
#define _GNU_SOURCE
#include "phone_link.h"

#include <stdlib.h>

#ifdef __EMSCRIPTEN__   // a page in a browser cannot listen for anybody
int  phone_link_start(const PhoneWords *w) { (void)w; return 0; }
const char *phone_link_address(void) { return ""; }
int  phone_link_visited(void) { return 0; }
int  phone_link_take(char *dst, size_t size) { (void)dst; (void)size; return 0; }
void phone_link_answer(int accepted) { (void)accepted; }
void phone_link_part(const char *name, const char *type, char *body, size_t n) { (void)name; (void)type; (void)n; free(body); }
int  phone_link_sent(char **body) { (void)body; return 0; }
int  phone_link_near(void) { return 0; }
void phone_link_stop(void) {}
#else
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <poll.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif

#define GUESTS       8        // connections at once: a browser opens spare ones and says nothing on them
#define REQUEST_MAX  16384    // the headers of a phone's browser plus the text, with its % codes
#define POST_MAX     (512 << 10)   // what is posted to a part: thousands of channels, one by one
#define NEAR_MS      5000
#define SILENT_MS    15000    // a connection that never finished its request
#define VERDICT_MS   10000    // the app did not answer: the phone is told to try again

typedef struct { int fd, len, waiting; long long since; int room; char *buf; } Guest;
typedef struct { char name[16], type[48], *body; size_t n; } Part;
enum { V_NONE, V_SENT, V_TAKEN, V_YES, V_NO };

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_t thread;
enum { W_TITLE, W_HOW, W_PLACE, W_SEND, W_WRONG, W_SAVED, W_MORE, W_GONE, W_AGAIN, W_NEXT, WORDS };
static int   is_up, fdListen = -1, fdWake[2] = { -1, -1 };
static char  address[96], path[16];
static char *words[WORDS];                      // copies, in the order of PhoneWords
static int   leaving, visited, verdict;     // under the lock, like `sent`
static char  sent[PHONE_TEXT_MAX];
static Part  parts[PHONE_PARTS];            // under the lock, all three
static char *posted;
static long long askedAt;

static long long now_ms(void) {
  struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
  return (long long)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}
static void quiet(int fd) {
  fcntl(fd, F_SETFD, FD_CLOEXEC);           // plugins.c starts other programs: the port is not for them
  fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
}

// ---------------------------------------------------------------- the page
typedef struct { char *p; size_t n, max; } Out;
static void put(Out *o, const char *s) {
  size_t k = strlen(s);
  if (o->n + k < o->max) { memcpy(o->p + o->n, s, k + 1); o->n += k; }
}
static void putText(Out *o, const char *s) {     // a sentence, not markup
  char c[2] = { 0, 0 };
  for (; s && *s; s++)
    if (*s == '<') put(o, "&lt;"); else if (*s == '&') put(o, "&amp;"); else if (*s == '"') put(o, "&quot;");
    else { c[0] = *s; put(o, c); }
}
enum { P_FORM, P_WRONG, P_SAVED, P_GONE };
static void page(Out *o, int kind) {
  put(o, "<!DOCTYPE html><html><head><meta charset=\"utf-8\">"
         "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\"><title>");
  putText(o, words[W_TITLE]);
  put(o, "</title><style>"
         "*{box-sizing:border-box}body{margin:0;background:#0d0d12;color:#f4f2ee;"
         "font:17px/1.45 -apple-system,system-ui,Roboto,sans-serif}"
         "main{max-width:480px;margin:0 auto;padding:40px 22px}"
         "h1{font-size:26px;line-height:1.2;margin:0 0 10px}p{margin:0 0 20px;color:#b4b2ba}"
         "textarea{width:100%;height:132px;resize:none;padding:14px;border:1px solid #4a4954;border-radius:12px;"
         "background:#191920;color:#f4f2ee;font:16px/1.4 ui-monospace,Menlo,monospace}"
         "textarea:focus{outline:2px solid #ffc46b;border-color:transparent}"
         "button{width:100%;margin-top:16px;padding:16px;border:0;border-radius:12px;"
         "background:#f4f2ee;color:#0d0d12;font-family:inherit;font-size:18px;font-weight:600}"
         ".no{color:#ffb3a1}a{color:#ffc46b}</style></head><body><main><h1>");
  if (kind == P_SAVED || kind == P_GONE) {
    putText(o, words[kind == P_SAVED ? W_SAVED : W_TITLE]);
    put(o, "</h1><p>");
    putText(o, words[kind == P_SAVED ? W_MORE : W_GONE]);
    put(o, "</p>");
    if (kind == P_SAVED && words[W_AGAIN][0]) { put(o, "<p><a href=\"?\">"); putText(o, words[W_AGAIN]); put(o, "</a></p>"); }
  } else {
    putText(o, words[W_TITLE]);
    put(o, kind == P_WRONG ? "</h1><p class=\"no\" role=\"alert\">" : "</h1><p>");
    putText(o, words[kind == P_WRONG ? W_WRONG : W_HOW]);
    put(o, "</p><form method=\"post\"><textarea name=\"k\" autofocus required autocomplete=\"off\" "
           "autocapitalize=\"off\" autocorrect=\"off\" spellcheck=\"false\" placeholder=\"");
    putText(o, words[W_PLACE]);
    put(o, "\" aria-label=\"");
    putText(o, words[W_PLACE]);
    put(o, "\"></textarea><button>");
    putText(o, words[W_SEND]);
    put(o, "</button></form>");
  }
  put(o, "</main></body></html>");
}
static void part(Guest *g) { if (g->fd >= 0) close(g->fd); free(g->buf); memset(g, 0, sizeof *g); g->fd = -1; }
static void answer(Guest *g, const char *head, int n, const char *body, size_t size) {
  struct timeval two = { 2, 0 };
  fcntl(g->fd, F_SETFL, fcntl(g->fd, F_GETFL, 0) & ~O_NONBLOCK);
  setsockopt(g->fd, SOL_SOCKET, SO_SNDTIMEO, &two, sizeof two);
  if (send(g->fd, head, (size_t)n, MSG_NOSIGNAL) == n) {
    size_t done = 0;
    while (done < size) {
      ssize_t k = send(g->fd, body + done, size - done, MSG_NOSIGNAL);
      if (k <= 0) break;
      done += (size_t)k;
    }
  }
  shutdown(g->fd, SHUT_WR);
  part(g);
}
static void reply(Guest *g, int kind, int headOnly) {
  static char body[8192];
  char head[420]; Out o = { body, 0, sizeof body };
  if (kind == P_SAVED && words[W_NEXT][0]) {
    answer(g, head, snprintf(head, sizeof head, "HTTP/1.1 303 See Other\r\nLocation: /%s/%s\r\nCache-Control: no-store\r\nContent-Length: 0\r\nConnection: close\r\n\r\n", path, words[W_NEXT]), "", 0);
    return;
  }
  body[0] = 0; page(&o, kind);
  int n = snprintf(head, sizeof head,
    "HTTP/1.1 %s\r\nContent-Type: text/html; charset=utf-8\r\nContent-Length: %zu\r\n"
    "Cache-Control: no-store\r\nReferrer-Policy: no-referrer\r\nX-Frame-Options: DENY\r\n"
    "Content-Security-Policy: default-src 'none'; style-src 'unsafe-inline'; form-action 'self'\r\n"
    "Connection: close\r\n\r\n",
    kind == P_GONE ? "404 Not Found" : kind == P_WRONG ? "422 Unprocessable Entity" : "200 OK", o.n);
  answer(g, head, n, body, headOnly ? 0 : o.n);
}
// A part: whole, as it is at this moment. 0 = there is none of that name.
static int replyPart(Guest *g, const char *name, size_t len, int headOnly) {
  char head[520], type[48] = "", *copy = NULL;
  size_t n = 0;
  int n_, found = 0;
  pthread_mutex_lock(&lock);
  for (int i = 0; i < PHONE_PARTS && !found; i++)
    if (parts[i].body && strlen(parts[i].name) == len && !strncmp(parts[i].name, name, len)) {
      found = 1; n = parts[i].n; snprintf(type, sizeof type, "%s", parts[i].type);
      if ((copy = malloc(n + 1))) memcpy(copy, parts[i].body, n);
    }
  if (found) { visited = 1; askedAt = now_ms(); }
  pthread_mutex_unlock(&lock);
  if (!found) return 0;
  if (!copy) { part(g); return 1; }
  n_ = snprintf(head, sizeof head,
    "HTTP/1.1 200 OK\r\nContent-Type: %s; charset=utf-8\r\nContent-Length: %zu\r\n"
    "Cache-Control: no-store\r\nReferrer-Policy: no-referrer\r\nX-Frame-Options: DENY\r\nX-Content-Type-Options: nosniff\r\n"
    "Content-Security-Policy: default-src 'none'; style-src 'unsafe-inline'; script-src 'self'; connect-src 'self'; img-src data:; form-action 'self'\r\n"
    "Connection: close\r\n\r\n", type, n);
  answer(g, head, n_, copy, headOnly ? 0 : n);
  free(copy);
  return 1;
}

// ------------------------------------------------------------- the request
static int hex(int c) { return c >= '0' && c <= '9' ? c - '0' : (c | 32) >= 'a' && (c | 32) <= 'f' ? (c | 32) - 'a' + 10 : -1; }
// The field `k` of a form, as text. A line break or any control becomes a space.
static void formText(const char *b, char *dst, size_t size) {
  size_t n = 0;
  while (*b && strncmp(b, "k=", 2)) { b = strchr(b, '&'); if (!b) { *dst = 0; return; } b++; }
  if (*b) b += 2;
  for (; *b && *b != '&' && n + 1 < size; b++) {
    int c = (unsigned char)*b;
    if (c == '+') c = ' ';
    else if (c == '%' && hex(b[1]) >= 0 && hex(b[2]) >= 0) { c = hex(b[1]) * 16 + hex(b[2]); b += 2; }
    dst[n++] = (char)(c < 32 || c == 127 ? ' ' : c);
  }
  dst[n] = 0;
}
// 1 = the whole request is here; *body is where its text begins. -1 = never will be.
static int toPart(const Guest *g) {          // it is posted to a part: that one may be long
  size_t n = strlen(path);
  return !strncmp(g->buf, "POST /", 6) && !strncmp(g->buf + 6, path, n) && g->buf[6 + n] == '/';
}
static int complete(Guest *g, char **body) {
  char *end = strstr(g->buf, "\r\n\r\n"), *l;
  long want = 0;
  if (!end) return g->len >= REQUEST_MAX ? -1 : 0;
  for (l = strstr(g->buf, "\r\n"); l && l < end; l = strstr(l + 2, "\r\n"))
    if (!strncasecmp(l + 2, "Content-Length:", 15)) want = strtol(l + 17, NULL, 10);
  *body = end + 4;
  { long max = toPart(g) ? POST_MAX : REQUEST_MAX, all = (long)(*body - g->buf);
    if (want < 0 || want > max || all + want > max) return -1;
    all += want;
    if (all > g->room) {
      long off = (long)(*body - g->buf);
      char *m = realloc(g->buf, (size_t)all + 1);
      if (!m) return -1;
      g->buf = m; g->room = (int)all; *body = m + off;
    } }
  return g->len - (int)(*body - g->buf) >= want;
}
static void serve(Guest *g, int anyWaiting) {
  char *body = NULL, *at; size_t n = strlen(path);
  int r = complete(g, &body), post = !strncmp(g->buf, "POST ", 5), head = !strncmp(g->buf, "HEAD ", 5);
  if (!r) return;
  if (r < 0) { part(g); return; }
  at = strchr(g->buf, ' ');
  if ((!post && !head && strncmp(g->buf, "GET ", 4)) || !at || at[1] != '/' ||
      strncmp(at + 2, path, n) || (at[2 + n] != ' ' && at[2 + n] != '?' && at[2 + n] != '/')) { reply(g, P_GONE, head); return; }
  if (at[2 + n] == '/') {
    const char *name = at + 3 + n;
    if (post) {
      static const char ok[] = "HTTP/1.1 204 No Content\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n";
      pthread_mutex_lock(&lock);
      free(posted); posted = strdup(body); askedAt = now_ms();
      pthread_mutex_unlock(&lock);
      answer(g, ok, (int)sizeof ok - 1, "", 0);
    } else if (!replyPart(g, name, strcspn(name, " ?"), head)) reply(g, P_GONE, head);
    return;
  }
  if (!post) {
    if (!head) { pthread_mutex_lock(&lock); visited = 1; pthread_mutex_unlock(&lock); }
    reply(g, P_FORM, head);
    return;
  }
  if (anyWaiting) return;            // one text at a time: this one is looked at next round
  pthread_mutex_lock(&lock);
  visited = 1;
  formText(body, sent, sizeof sent);
  verdict = V_SENT;
  pthread_mutex_unlock(&lock);
  memset(g->buf, 0, (size_t)g->room);
  g->len = 0; g->waiting = 1; g->since = now_ms();
}

static void *work(void *unused) {
  static Guest guest[GUESTS];
  (void)unused;
  for (int i = 0; i < GUESTS; i++) { memset(&guest[i], 0, sizeof guest[i]); guest[i].fd = -1; }
  for (;;) {
    struct pollfd p[GUESTS + 2]; int of[GUESTS + 2], n = 2, waiting = -1, stop, v;
    p[0] = (struct pollfd){ fdListen, POLLIN, 0 }; p[1] = (struct pollfd){ fdWake[0], POLLIN, 0 };
    for (int i = 0; i < GUESTS; i++)
      if (guest[i].fd >= 0) { p[n] = (struct pollfd){ guest[i].fd, POLLIN, 0 }; of[n++] = i; }
    poll(p, (nfds_t)n, 500);
    if (p[1].revents) { char c[16]; while (read(fdWake[0], c, sizeof c) > 0) {} }
    for (int k = 2; k < n; k++) {
      Guest *g = &guest[of[k]]; char c[256]; ssize_t r;
      if (!p[k].revents) continue;
      if (g->waiting) {              // nothing more to hear from this one, unless it left
        r = recv(g->fd, c, sizeof c, 0);
        if (!r || (r < 0 && errno != EAGAIN && errno != EINTR)) part(g);
        continue;
      }
      r = g->len < g->room ? recv(g->fd, g->buf + g->len, (size_t)(g->room - g->len), 0) : 0;
      if (r > 0) { g->len += (int)r; g->buf[g->len] = 0; }
      else if (!r || (errno != EAGAIN && errno != EINTR)) part(g);
    }
    for (int i = 0; i < GUESTS; i++) if (guest[i].fd >= 0 && guest[i].waiting) waiting = i;
    pthread_mutex_lock(&lock);
    v = verdict; stop = leaving;
    if (v == V_YES || v == V_NO) verdict = V_NONE;
    else if (v != V_NONE && (waiting < 0 || now_ms() - guest[waiting].since > VERDICT_MS)) { verdict = V_NONE; v = V_NO; }
    if (verdict == V_NONE) memset(sent, 0, sizeof sent);
    pthread_mutex_unlock(&lock);
    if (waiting >= 0 && (v == V_YES || v == V_NO)) { reply(&guest[waiting], v == V_YES ? P_SAVED : P_WRONG, 0); waiting = -1; }
    if (stop) break;
    if (p[0].revents) {
      int fd = accept(fdListen, NULL, NULL), old = -1;
      if (fd >= 0) {
        quiet(fd);
        for (int i = 0; i < GUESTS && old < 0; i++) if (guest[i].fd < 0) old = i;
        for (int i = 0; i < GUESTS && (old < 0 || guest[old].fd >= 0); i++)
          if (!guest[i].waiting && (old < 0 || guest[i].since < guest[old].since)) old = i;
        part(&guest[old]);
        guest[old].buf = calloc(1, REQUEST_MAX + 1); guest[old].room = REQUEST_MAX;
        if (!guest[old].buf) { close(fd); continue; }
        guest[old].fd = fd; guest[old].since = now_ms();
      }
    }
    for (int i = 0; i < GUESTS; i++) {
      if (guest[i].fd < 0 || guest[i].waiting) continue;
      if (guest[i].len) serve(&guest[i], waiting >= 0);
      if (guest[i].fd >= 0 && guest[i].waiting) waiting = i;
      if (guest[i].fd >= 0 && !guest[i].waiting && now_ms() - guest[i].since > SILENT_MS) part(&guest[i]);
    }
  }
  for (int i = 0; i < GUESTS; i++) part(&guest[i]);
  return NULL;
}

// ------------------------------------------------------------ the address
// The TV's own address on the network that leads out. Connecting a UDP socket sends
// nothing: it only asks the system which way it would go (192.0.2.1 is nobody's).
static int ownAddress(char *dst, size_t size) {
  struct sockaddr_in a; socklen_t len = sizeof a;
  int fd = socket(AF_INET, SOCK_DGRAM, 0), ok = 0;
  memset(&a, 0, sizeof a); a.sin_family = AF_INET; a.sin_port = htons(9);
  inet_pton(AF_INET, "192.0.2.1", &a.sin_addr);
  if (fd >= 0) {
    ok = !connect(fd, (struct sockaddr *)&a, sizeof a) && !getsockname(fd, (struct sockaddr *)&a, &len) &&
         a.sin_addr.s_addr != htonl(INADDR_ANY) && (ntohl(a.sin_addr.s_addr) >> 24) != 127;
    close(fd);
  }
  if (!ok) {                          // no way out: any network it is on will do
    struct ifaddrs *all = NULL, *i;
    if (getifaddrs(&all)) return 0;
    for (i = all; i && !ok; i = i->ifa_next)
      if (i->ifa_addr && i->ifa_addr->sa_family == AF_INET && (i->ifa_flags & IFF_UP) && !(i->ifa_flags & IFF_LOOPBACK)) {
        a = *(struct sockaddr_in *)(void *)i->ifa_addr; ok = 1;
      }
    freeifaddrs(all);
  }
  return ok && inet_ntop(AF_INET, &a.sin_addr, dst, (socklen_t)size);
}
static int listenAt(int port) {
  struct sockaddr_in a; int one = 1, fd = socket(AF_INET, SOCK_STREAM, 0);
  if (fd < 0) return -1;
  quiet(fd);
  setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
  memset(&a, 0, sizeof a); a.sin_family = AF_INET; a.sin_port = htons((unsigned short)port);
  a.sin_addr.s_addr = htonl(INADDR_ANY);
  if (bind(fd, (struct sockaddr *)&a, sizeof a) || listen(fd, 8)) { int e = errno; close(fd); errno = e; return -1; }
  return fd;
}
static int randomPath(void) {
  static const char of[] = "abcdefghjkmnpqrstuvwxyz23456789";   // nothing that looks like another
  unsigned char r[8]; int fd = open("/dev/urandom", O_RDONLY), ok;
  if (fd < 0) return 0;
  ok = read(fd, r, sizeof r) == (ssize_t)sizeof r;
  close(fd);
  for (size_t i = 0; i < sizeof r; i++) path[i] = of[r[i] % (sizeof of - 1)];
  path[sizeof r] = 0;
  return ok;
}

static void letGo(void) {
  if (fdListen >= 0) close(fdListen);
  for (int i = 0; i < 2; i++) { if (fdWake[i] >= 0) close(fdWake[i]); fdWake[i] = -1; }
  for (int i = 0; i < WORDS; i++) { free(words[i]); words[i] = NULL; }
  for (int i = 0; i < PHONE_PARTS; i++) { free(parts[i].body); memset(&parts[i], 0, sizeof parts[i]); }
  free(posted); posted = NULL; askedAt = 0;
  fdListen = -1; address[0] = 0;
}
int phone_link_start(const PhoneWords *w) {
  static const int PORTS[] = { 8410, 18410, 0 };   // 0: whichever is free
  const char *const all[WORDS] = { w->title, w->how, w->place, w->send, w->wrong, w->saved, w->savedMore, w->gone, w->again, w->next };
  struct sockaddr_in a; socklen_t len = sizeof a; char ip[INET_ADDRSTRLEN];
  if (is_up) return 1;
  if (!ownAddress(ip, sizeof ip) || !randomPath()) { printf("[phone] no network address\n"); fflush(stdout); return 0; }
  for (size_t i = 0; i < sizeof PORTS / sizeof *PORTS && fdListen < 0; i++) fdListen = listenAt(PORTS[i]);
  if (fdListen < 0 || getsockname(fdListen, (struct sockaddr *)&a, &len) || pipe(fdWake)) {
    printf("[phone] cannot listen: %s\n", strerror(errno)); fflush(stdout);
    letGo(); return 0;
  }
  quiet(fdWake[0]); quiet(fdWake[1]);
  for (int i = 0; i < WORDS; i++) words[i] = strdup(all[i] ? all[i] : "");
  leaving = visited = 0; verdict = V_NONE; memset(sent, 0, sizeof sent);
  if (pthread_create(&thread, NULL, work, NULL)) { letGo(); return 0; }
  is_up = 1;
  snprintf(address, sizeof address, "http://%s:%d/%s", ip, ntohs(a.sin_port), path);
  printf("[phone] the page is up on port %d\n", ntohs(a.sin_port)); fflush(stdout);   // not its address: logs get sent
  return 1;
}
const char *phone_link_address(void) { return address; }
int phone_link_visited(void) {
  pthread_mutex_lock(&lock); int v = visited; pthread_mutex_unlock(&lock);
  return v;
}
static void wake(void) { if (fdWake[1] >= 0 && write(fdWake[1], "", 1) < 0) { /* it looks every half second */ } }
int phone_link_take(char *dst, size_t size) {
  int got = 0;
  pthread_mutex_lock(&lock);
  if (verdict == V_SENT) { got = 1; verdict = V_TAKEN; snprintf(dst, size, "%s", sent); memset(sent, 0, sizeof sent); }
  pthread_mutex_unlock(&lock);
  return got;
}
void phone_link_answer(int accepted) {
  pthread_mutex_lock(&lock);
  if (verdict == V_TAKEN) verdict = accepted ? V_YES : V_NO;
  pthread_mutex_unlock(&lock);
  wake();
}
void phone_link_part(const char *name, const char *type, char *body, size_t n) {
  int to = -1;
  if (!is_up || !body) { free(body); return; }
  pthread_mutex_lock(&lock);
  for (int i = 0; i < PHONE_PARTS; i++) {
    if (parts[i].body && !strcmp(parts[i].name, name)) { to = i; break; }
    if (!parts[i].body && to < 0) to = i;
  }
  if (to >= 0) {
    free(parts[to].body);
    snprintf(parts[to].name, sizeof parts[to].name, "%s", name); snprintf(parts[to].type, sizeof parts[to].type, "%s", type);
    parts[to].body = body; parts[to].n = n;
  } else free(body);
  pthread_mutex_unlock(&lock);
}
int phone_link_sent(char **body) {
  pthread_mutex_lock(&lock);
  *body = posted; posted = NULL;
  pthread_mutex_unlock(&lock);
  return *body != NULL;
}
int phone_link_near(void) {
  pthread_mutex_lock(&lock); int v = askedAt && now_ms() - askedAt < NEAR_MS; pthread_mutex_unlock(&lock);
  return v;
}
void phone_link_stop(void) {
  if (!is_up) return;
  pthread_mutex_lock(&lock); leaving = 1; pthread_mutex_unlock(&lock);
  wake();
  pthread_join(thread, NULL);
  is_up = 0; letGo();
  printf("[phone] the page is closed\n"); fflush(stdout);
}
#endif
