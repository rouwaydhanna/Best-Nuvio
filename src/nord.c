// See nord.h.
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "nord.h"
#include "net.h"
#include "data.h"
#include "live_relay.h"

#include <ctype.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>

#define FILE_    "nord.txt"            // user, then the word, a line each
#define SERVERS  5                     // of a country, the ones Nord calls least busy
#define PLACES   12                    // countries remembered
#define KEEP_S   3600                  // how long

// Nord's own numbers for the countries it has servers in (api.nordvpn.com/v1/servers/countries).
static const char IDS[] =
  "AD5 AE226 AF1 AG9 AL2 AM11 AO6 AR10 AT14 AU13 AZ15 BA27 BB19 BD18 BE21 BF34 BG33 BH17 BJ23 BM24 BN32 "
  "BO26 BR30 BS16 BT25 BW28 BZ22 CA38 CH209 CL43 CO47 CR52 CV39 CY56 CZ57 DE81 DK58 DO61 DZ3 EC63 EE68 "
  "EG64 ES202 ET69 FI73 FJ72 FR74 GB227 GE80 GH82 GL85 GM79 GR84 GT89 GU88 GY92 HK97 HN96 HR54 HU98 "
  "ID101 IE104 IL105 IM243 IN100 IQ103 IS99 IT106 JE244 JM107 JO109 JP108 KE111 KG117 KH36 KM48 KR114 "
  "KW116 KY40 KZ110 LA118 LB120 LC184 LI124 LK203 LR122 LT125 LU126 LV119 LY123 MA147 MC143 MD142 ME146 "
  "MG129 MK128 MM149 MN144 MR137 MT134 MU138 MV132 MW130 MX140 MY131 MZ148 NG159 NL153 NO163 NP152 "
  "NZ156 PA168 PE171 PG169 PH172 PK165 PL174 PR176 PT175 PY170 QA177 RO179 RS192 SC193 SE208 SG195 "
  "SI197 SK196 SL194 SN191 SO199 SR205 SV65 TD42 TH214 TJ212 TN219 TR220 TT218 TW211 TZ213 UA225 US228 "
  "UY230 UZ231 VE233 VN234 YE239 ZA200 ZM240 ";

typedef struct { char code[4], host[SERVERS][64]; int n, at; time_t since; } Place;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static Place place[PLACES];
static char user[64], word[64], roots[512];
static int loaded;
static _Thread_local int usedAt;          // which one of the country this thread went through

void nord_dir(const char *dirArt) { snprintf(roots, sizeof roots, "%s/net/roots.pem", dirArt); }

// -------------------------------------------------------------- the login
// Both parts are 24 letters and digits. Whatever was copied along with them (their names, the
// heading of the page) is shorter words. An address with @ is the other login, the wrong one.
int nord_read(const char *text, char *u, char *w, unsigned size) {
  int found = 0;
  u[0] = w[0] = 0;
  if (!text || strchr(text, '@')) return 0;
  while (*text) {
    size_t n = 0;
    while (isalnum((unsigned char)text[n])) n++;
    if (n >= 16) {
      if (n >= size || found == 2) return 0;
      snprintf(found ? w : u, size, "%.*s", (int)n, text);
      found++;
    }
    text += n ? n : 1;
  }
  return found == 2;
}
static void load(void) {               // with the lock
  char *t;
  if (loaded) return;
  loaded = 1;
  t = data_read(FILE_);
  if (!t || !nord_read(t, user, word, sizeof user)) user[0] = word[0] = 0;
  free(t);
}
int nord_ready(void) {
  int r;
  pthread_mutex_lock(&lock); load(); r = user[0] != 0; pthread_mutex_unlock(&lock);
  return r;
}
int nord_login(const char *text) {
  char u[64], w[64], both[140];
  int ok;
  if (!text || !text[0]) {
    char *was = data_read(FILE_);
    ok = was ? data_erase(FILE_) : 1;
    free(was);
    u[0] = w[0] = 0;
  } else {
    if (!nord_read(text, u, w, sizeof u)) return 0;
    snprintf(both, sizeof both, "%s\n%s\n", u, w);
    ok = data_write(FILE_, both);
  }
  if (!ok) return 0;
  pthread_mutex_lock(&lock);
  memcpy(user, u, sizeof user); memcpy(word, w, sizeof word); loaded = 1;
  pthread_mutex_unlock(&lock);
  return 1;
}

// ------------------------------------------------------------ the servers
static int idOf(const char *code) {
  char want[4];
  const char *p;
  if (!code || strlen(code) != 2) return 0;
  snprintf(want, sizeof want, "%s", !strcasecmp(code, "UK") ? "GB" : code);
  want[0] = (char)toupper((unsigned char)want[0]); want[1] = (char)toupper((unsigned char)want[1]);
  for (p = IDS; (p = strstr(p, want)) != NULL; p++) if (p == IDS || p[-1] == ' ') return atoi(p + 2);
  return 0;
}
int nord_has(const char *country) { return idOf(country) > 0; }

static const char *fake(void) {        // a pretend Nord, for tests and walks: "PORT API ROOTS". Never on the TV
#ifdef NV_MAC_VIDEO
  const char *f = getenv("NV_FAKE_NORD");
  return f && f[0] ? f : NULL;
#else
  return NULL;
#endif
}
static int ask(int id, Place *p) {     // the least busy ones of a country
  char url[400], base[128] = "https://api.nordvpn.com", *t, *at;
  if (fake()) sscanf(fake(), "%*d %127s", base);
  snprintf(url, sizeof url, "%s/v1/servers/recommendations?filters%%5Bcountry_id%%5D=%d"
           "&filters%%5Bservers_technologies%%5D%%5Bidentifier%%5D=proxy_ssl&limit=%d&fields%%5Bservers.hostname%%5D", base, id, SERVERS);
  net_via(NULL);
  t = net_download(url, 8);
  p->n = p->at = 0;
  for (at = t; at && p->n < SERVERS && (at = strstr(at, "\"hostname\"")) != NULL; ) {
    char host[64];
    const char *dot;
    at += 10;
    if (sscanf(at, " : \"%63[a-z0-9.-]\"", host) != 1 || !(dot = strstr(host, ".nordvpn.com")) || dot[12] || (size_t)(dot - host) > 40) continue;
    // "uk2611.nordvpn.com" is the same machine; this name is the one Nord gives for the proxy.
    snprintf(p->host[p->n++], sizeof p->host[0], "%.*s.proxy.nordvpn.com", (int)(dot - host), host);
  }
  free(t);
  return p->n;
}
static Place *placeOf(const char *code) {   // with the lock
  for (int i = 0; i < PLACES; i++) if (place[i].code[0] && !strcasecmp(place[i].code, code)) return &place[i];
  return NULL;
}
int nord_through(const char *country) {
  NetVia v;
  Place *p, fresh;
  int ready, id = idOf(country), have;
  net_via(NULL);
  if (!id) return 0;
  memset(&v, 0, sizeof v);
  pthread_mutex_lock(&lock);
  load();
  ready = user[0] != 0;
  p = placeOf(country);
  have = p && p->n && time(NULL) - p->since < KEEP_S;
  pthread_mutex_unlock(&lock);
  if (!ready) return 0;
  if (!have) {
    memset(&fresh, 0, sizeof fresh);
    snprintf(fresh.code, sizeof fresh.code, "%s", country);
    fresh.since = time(NULL);
    ask(id, &fresh);
    pthread_mutex_lock(&lock);
    p = placeOf(country);
    if (fresh.n) {
      if (!p) { p = &place[0]; for (int i = 1; i < PLACES; i++) if (place[i].since < p->since) p = &place[i]; }
      *p = fresh;
    }
    pthread_mutex_unlock(&lock);
  }
  pthread_mutex_lock(&lock);
  p = placeOf(country);
  ready = p && p->n && user[0];
  if (ready) {
    snprintf(v.host, sizeof v.host, "%s", p->host[(usedAt = p->at) % p->n]);
    snprintf(v.user, sizeof v.user, "%s", user); snprintf(v.word, sizeof v.word, "%s", word);
  }
  pthread_mutex_unlock(&lock);
  if (!ready) return 0;
  v.port = 89;
  snprintf(v.roots, sizeof v.roots, "%s", roots);
  if (fake()) { sscanf(fake(), "%d %*s %511s", &v.port, v.roots); snprintf(v.host, sizeof v.host, "localhost"); }
  net_via(&v);
  memset(&v, 0, sizeof v);
  return 1;
}
void nord_next(const char *country) {
  Place *p;
  pthread_mutex_lock(&lock);
  // Several threads can find the same one bad: only the first moves on.
  if ((p = placeOf(country)) && p->at == usedAt && ++p->at >= p->n) p->since = 0;     // all of them were tried: ask for others
  pthread_mutex_unlock(&lock);
}
void nord_direct(void) { net_via(NULL); }

// --------------------------------------------------------------- the test
// BBC channels as the public lists have them. The same one under two names, and two others,
// since which of them still answer can only be seen from the UK: the log says it of each.
static const char *const BBC[] = {
  "https://vs-hls-pushb-uk-live.akamaized.net/x=4/i=urn:bbc:pips:service:bbc_one_scotland_hd/iptv_hd_abr_v1.m3u8",
  "https://vs-hls-pushb-uk-live.akamaized.net/x=4/i=urn:bbc:pips:service:bbc_one_scotland_hd/pc_hd_abr_v2.m3u8",
  "https://vs-hls-push-uk-live.akamaized.net/x=4/i=urn:bbc:pips:service:bbc_two_hd/iptv_hd_abr_v1.m3u8",
  "https://vs-hls-pushb-uk-live.akamaized.net/x=4/i=urn:bbc:pips:service:bbc_four_hd/iptv_hd_abr_v1.m3u8",
};
#define NBBC (int)(sizeof BBC / sizeof BBC[0])
#define LISTS 24
static pthread_mutex_t testLock = PTHREAD_MUTEX_INITIALIZER;
static NordTest T;
static _Atomic unsigned turn;          // another number: the test that runs is nobody's any more

typedef struct { char *at[LISTS]; int n; } Lists;
typedef struct { unsigned mine; long long bytes; struct timespec first, last; } Piece;

static int mine(unsigned t) { return atomic_load(&turn) == t; }
static void tell(unsigned t, const NordTest *n) { pthread_mutex_lock(&testLock); if (mine(t)) T = *n; pthread_mutex_unlock(&testLock); }
static int addList(void *who, const char *url) {
  Lists *l = who;
  if (l->n >= LISTS || !(l->at[l->n] = strdup(url))) return -1;
  return l->n++;
}
static int none(void *who, const char *url) { (void)who; (void)url; return -1; }
static int takes(void *u, const char *data, size_t n) {
  Piece *p = u;
  (void)data;
  clock_gettime(CLOCK_MONOTONIC, &p->last);
  if (!p->bytes) p->first = p->last;
  p->bytes += (long long)n;
  return mine(p->mine);
}
static int stops(void *u) { return !mine(((Piece *)u)->mine); }

// The best quality of a main list, and the last piece in it, timed. Mbit/s, 0 = nothing came.
static int pieceOf(unsigned t, const char *text, const char *base, int *fast) {
  Lists l = { { 0 }, 0 };
  Piece p = { .mine = t };
  NetStream r;
  char *plain = live_relay_plain(text, base, addList, &l), *list = NULL, *whole = NULL, *last = NULL, final[2048];
  long best = 0;
  int which = -1, st = 0, mbit = 0;
  for (char *s = plain; s && (s = strstr(s, "#EXT-X-STREAM-INF:")) != NULL; s++) {
    const char *b = strstr(s, "BANDWIDTH="), *next = strchr(s, '\n');
    if (b && b > s && b[-1] == '-') b = strstr(b + 1, ",BANDWIDTH=") ? strstr(b + 1, ",BANDWIDTH=") + 1 : b;
    if (b && next && b < next && atol(b + 10) > best) { best = atol(b + 10); which = atoi(next + 1); }
  }
  if (which >= 0 && which < l.n) list = net_download_page(l.at[which], 10, NULL, 1000000, &st, final, sizeof final);
  if (list && st == 200) whole = live_relay_plain(list, final[0] ? final : l.at[which], none, NULL);
  for (char *ctx = NULL, *s = whole ? strtok_r(whole, "\n", &ctx) : NULL; s; s = strtok_r(NULL, "\n", &ctx)) if (s[0] != '#') last = s;
  printf("[nord] quality %d of %d, %ld kbit/s: HTTP %d, %s\n", which + 1, l.n, best / 1000, st, last ? "has pieces" : "no pieces");
  if (last && mine(t)) {
    double s;
    net_stream(last, NULL, 0, 0, 8000, takes, stops, &p, &r, NULL, 0);
    s = (double)(p.last.tv_sec - p.first.tv_sec) + (double)(p.last.tv_nsec - p.first.tv_nsec) / 1e9;
    if (r.status >= 200 && r.status < 300 && p.bytes > 20000) {
      if (s < .001) s = .001;
      mbit = (int)((double)p.bytes * 8 / 1e6 / s + .5);
      if (mbit < 1) mbit = 1;
      if (mbit > 999) mbit = 999;
      *fast = (double)mbit * 1e6 > (double)best * 1.3;
    }
    printf("[nord] a piece: HTTP %d, %lld bytes in %.2f s, %d Mbit/s\n", r.status, p.bytes, s, mbit);
  }
  for (int i = 0; i < l.n; i++) free(l.at[i]);
  free(plain); free(list); free(whole);
  return mbit;
}
static void *testThread(void *arg) {
  const unsigned t = (unsigned)(size_t)arg;
  NordTest n = { .running = 1, .able = -1, .reached = -1, .login = -1, .country = -1, .bbc = -1 };
  char what[120], final[2048], *text;
  int st = 0;
  n.able = net_via_able(what, sizeof what);
  printf("[nord] test: %s, %s\n", what, n.able ? "can use a secure proxy" : "no secure proxy");
  tell(t, &n);
  for (int i = 0; n.able && i < 3 && mine(t) && n.login != 0 && n.bbc != 1; i++) {
    if (!nord_through("UK")) { if (n.reached < 0) n.reached = 0; printf("[nord] no server to try\n"); break; }
    st = 0;
    text = net_download_st("https://api.nordvpn.com/v1/helpers/ips/insights", 15, NULL, &st);
    { const int via = net_via_status();
      const char *c = text ? strstr(text, "\"country_code\"") : NULL;
      char code[8] = "";
      if (c) sscanf(c + 14, " : \"%7[A-Z]\"", code);
      printf("[nord] server %d: the proxy says %d, the page %d, seen from %s\n", i + 1, via, st, code[0] ? code : "?");
      fflush(stdout);
      if (via) n.reached = 1;
      if (via == 407 || via == 401 || via == 403) n.login = 0;
      if (via == 200) n.login = 1;
      if (code[0]) n.country = !strcmp(code, "GB");
    }
    free(text);
    if (n.reached < 0 && i == 2) n.reached = 0;
    tell(t, &n);
    if (n.login != 1) { nord_next("UK"); continue; }
    for (int k = 0; k < NBBC && mine(t); k++) {
      text = net_download_page(BBC[k], 10, NULL, 1000000, &st, final, sizeof final);
      printf("[nord] BBC %d: HTTP %d%s\n", k + 1, st, text && !strncmp(text, "#EXTM3U", 7) ? ", a playlist" : "");
      if (st == 200 && text && !strncmp(text, "#EXTM3U", 7) && n.bbc != 1) {
        int fast = 0, mbit = pieceOf(t, text, final[0] ? final : BBC[k], &fast);
        if (mbit) { n.bbc = 1; n.mbit = mbit; n.fast = fast; tell(t, &n); }
      }
      free(text);
    }
    fflush(stdout);
    if (n.bbc != 1) nord_next("UK");   // a server the BBC knows: another one may do
  }
  if (n.login == 1 && n.bbc < 0) n.bbc = 0;
  if (n.login == 1 && n.country < 0) n.country = 0;
  nord_direct();
  n.running = 0; n.done = 1;
  tell(t, &n);
  return NULL;
}
void nord_test_start(void) {
  pthread_t h;
  unsigned t = atomic_fetch_add(&turn, 1) + 1;
  pthread_mutex_lock(&testLock);
  T = (NordTest){ .running = 1, .able = -1, .reached = -1, .login = -1, .country = -1, .bbc = -1 };
  pthread_mutex_unlock(&testLock);
  if (pthread_create(&h, NULL, testThread, (void *)(size_t)t)) { T.running = 0; T.done = 1; T.reached = 0; }
  else pthread_detach(h);
}
void nord_test_stop(void) { atomic_fetch_add(&turn, 1); }
void nord_test(NordTest *t) { pthread_mutex_lock(&testLock); *t = T; pthread_mutex_unlock(&testLock); }
