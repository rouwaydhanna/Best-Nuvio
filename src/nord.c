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
#define ALL      "SE"                  // where all of Roroflix goes through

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
static pthread_mutex_t asking = PTHREAD_MUTEX_INITIALIZER;   // one thread asks Nord, the others wait for what it hears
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
  nord_all_again();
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

static const char *fake(void) {        // a pretend Nord, for tests and walks: "PORT API ROOTS", and maybe PORT of the Swedish servers. Never on the TV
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
  net_straight(1);                     // which servers there are is asked outside of them
  t = net_download(url, 8);
  net_straight(0);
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
// What was asked last for all of Roroflix, so that a start doesn't have to wait for it.
#define KEPT_  "nord-servers.txt"
static void kept(Place *p) {
  char *t = data_read(KEPT_), *ctx = NULL;
  for (char *l = t ? strtok_r(t, "\n", &ctx) : NULL; l && p->n < SERVERS; l = strtok_r(NULL, "\n", &ctx))
    if (strstr(l, ".proxy.nordvpn.com") && strlen(l) < sizeof p->host[0]) snprintf(p->host[p->n++], sizeof p->host[0], "%s", l);
  free(t);
}
static void keep(const Place *p) {
  char t[SERVERS * 65 + 1] = "";
  for (int i = 0; i < p->n; i++) { strcat(t, p->host[i]); strcat(t, "\n"); }
  data_write(KEPT_, t);
}
static int known(const char *country) {
  const Place *p;
  int r;
  pthread_mutex_lock(&lock);
  p = placeOf(country);
  r = p && p->n && time(NULL) - p->since < KEEP_S;
  pthread_mutex_unlock(&lock);
  return r;
}
// Asks Nord when it has to. Never from inside a request: it is one itself, on the same thread.
static void servers(const char *country) {
  Place *p, fresh;
  int had, id = idOf(country), all = !strcmp(country, ALL);
  if (!id || !nord_ready() || known(country)) return;
  pthread_mutex_lock(&asking);
  if (!known(country)) {
    memset(&fresh, 0, sizeof fresh);
    snprintf(fresh.code, sizeof fresh.code, "%s", country);
    pthread_mutex_lock(&lock); had = placeOf(country) != NULL; pthread_mutex_unlock(&lock);
    if (all && !had) kept(&fresh);
    if (!fresh.n && ask(id, &fresh) && all) keep(&fresh);
    fresh.since = time(NULL);
    pthread_mutex_lock(&lock);
    p = placeOf(country);
    if (fresh.n) {
      if (!p) { p = &place[0]; for (int i = 1; i < PLACES; i++) if (place[i].since < p->since) p = &place[i]; }
      *p = fresh;
    }
    pthread_mutex_unlock(&lock);
  }
  pthread_mutex_unlock(&asking);
}
static int viaOf(const char *country, NetVia *v) {      // 0 = no login, or no server known
  Place *p;
  int ready;
  pthread_mutex_lock(&lock);
  load();
  p = placeOf(country);
  ready = p && p->n && user[0];
  if (ready) {
    snprintf(v->host, sizeof v->host, "%s", p->host[(usedAt = p->at) % p->n]);
    snprintf(v->user, sizeof v->user, "%s", user); snprintf(v->word, sizeof v->word, "%s", word);
  }
  pthread_mutex_unlock(&lock);
  if (!ready) return 0;
  v->port = 89;
  snprintf(v->roots, sizeof v->roots, "%s", roots);
  if (fake()) { int se = 0; sscanf(fake(), "%d %*s %511s %d", &v->port, v->roots, &se); if (se && !strcasecmp(country, "SE")) v->port = se; snprintf(v->host, sizeof v->host, "localhost"); }
  return 1;
}
int nord_through(const char *country) {
  NetVia v;
  int ok;
  net_via(NULL);
  memset(&v, 0, sizeof v);
  servers(country);
  if ((ok = viaOf(country, &v))) net_via(&v);
  memset(&v, 0, sizeof v);
  return ok;
}
void nord_next(const char *country) {
  Place *p;
  pthread_mutex_lock(&lock);
  // Several threads can find the same one bad: only the first moves on.
  if ((p = placeOf(country)) && p->at == usedAt && ++p->at >= p->n) p->since = 0;     // all of them were tried: ask for others
  pthread_mutex_unlock(&lock);
}
void nord_direct(void) { net_via(NULL); }

// ---------------------------------------------------------- all of Roroflix
static pthread_mutex_t allLock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t allCall = PTHREAD_COND_INITIALIZER;      // the one that looks is called
static pthread_cond_t allCame = PTHREAD_COND_INITIALIZER;      // and has servers, or none
static struct {
  int want, paused, state, why, fails, refused, looks, called;
  long long lastOk, firstFail, lastCall;
  unsigned ups;
  char seen[4];
} A;

static long long msNow(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (long long)t.tv_sec * 1000 + t.tv_nsec / 1000000; }
static void *lookThread(void *u);
static void call(void) {                 // with allLock: somebody has to see to it now
  pthread_t t;
  A.called = 1; A.lastCall = msNow();
  if (A.looks) { pthread_cond_signal(&allCall); return; }
  A.looks = !pthread_create(&t, NULL, lookThread, NULL);
  if (A.looks) pthread_detach(t);
}
static void down(int why) {              // with allLock
  // Without a login only a login helps (begin): whoever was still asking with the old one has no say.
  if (A.state == NORD_OFF || (A.state == NORD_DOWN && (A.why == why || A.why == NORD_NO_LOGIN))) return;
  A.state = NORD_DOWN; A.why = why;
  pthread_cond_broadcast(&allCame);
  printf("[nord] all of it: down, %s\n", why == NORD_REFUSED ? "the login is refused" : why == NORD_NO_LOGIN ? "there is no login" : why == NORD_CANT ? "this TV can't" :
         why == NORD_NO_INTERNET ? "there is no internet" : "no server answers");
  fflush(stdout);
  if (why != NORD_CANT && why != NORD_NO_LOGIN && !A.looks) call();
}
static int goes(void) { return A.state == NORD_LOOKS || A.state == NORD_UP; }
static int allGive(NetVia *v) {
  struct timespec t;
  int go;
  clock_gettime(CLOCK_REALTIME, &t); t.tv_sec += 9;
  pthread_mutex_lock(&allLock);
  for (;;) {
    go = goes();
    if (go && !known(ALL) && msNow() - A.lastCall > 20000) call();     // old ones do until it has others
    if (!go || (go = viaOf(ALL, v))) break;
    if (pthread_cond_timedwait(&allCame, &allLock, &t)) break;         // the first requests wait for the first answer
  }
  pthread_mutex_unlock(&allLock);
  return go;
}
static void allHeard(int how) {
  const long long now = msNow();
  if (how != 1) nord_next(ALL);
  pthread_mutex_lock(&allLock);
  if (A.state != NORD_OFF && !(A.state == NORD_DOWN && A.why == NORD_NO_LOGIN)) {
    if (how == 1) {
      A.lastOk = now; A.fails = A.refused = 0; A.firstFail = 0;
      if (A.state != NORD_UP) { A.state = NORD_UP; A.why = 0; A.ups++; printf("[nord] all of it: up\n"); fflush(stdout); }
    } else {
      if (!A.fails++) A.firstFail = now;
      if (how < 0 && ++A.refused >= 3) down(NORD_REFUSED);
      // One server that doesn't answer is nothing yet. Several, and nothing that came through meanwhile, is.
      else if (how == 0 && A.fails >= 3 && now - A.lastOk > 6000) down(NORD_NO_ANSWER);
    }
  }
  pthread_mutex_unlock(&allLock);
}
static const NetAll ALLWAY = { allGive, allHeard };

// Looks whether we get through, and where the world sees us then. Once at the start, and again
// and again while it is down. It is over when there is nothing left to see to.
static int look(void) {                  // 1 = through, 0 = no, -1 = the login is refused
  char code[8] = "", *text;
  int st = 0, via;
  const char *c;
  NetVia v;
  memset(&v, 0, sizeof v);
  servers(ALL);
  pthread_mutex_lock(&allLock); pthread_cond_broadcast(&allCame); pthread_mutex_unlock(&allLock);
  if (!viaOf(ALL, &v)) return 0;
  net_via(&v); memset(&v, 0, sizeof v);
  text = net_download_st("https://api.nordvpn.com/v1/helpers/ips/insights", 15, NULL, &st);
  via = net_via_status();
  net_via(NULL);
  if ((c = text ? strstr(text, "\"country_code\"") : NULL)) sscanf(c + 14, " : \"%7[A-Z]\"", code);
  free(text);
  printf("[nord] all of it: the proxy says %d, the page %d, seen from %s\n", via, st, code[0] ? code : "?"); fflush(stdout);
  if (code[0]) { pthread_mutex_lock(&allLock); snprintf(A.seen, sizeof A.seen, "%.3s", code); pthread_mutex_unlock(&allLock); }
  return via == 407 || via == 401 ? -1 : via == 200 || st == 200;
}
static int internet(void) {              // Nord's own page answers outside of its servers
  Place p;
  memset(&p, 0, sizeof p);
  return ask(idOf(ALL), &p) > 0;
}
static void *lookThread(void *u) {
  static const int WAIT[] = { 2, 4, 8, 15, 30 };
  int turns = 0;
  (void)u;
  for (;;) {
    int r = 0;
    pthread_mutex_lock(&allLock);
    if (A.called) { A.called = 0; turns = 0; }
    if (A.state == NORD_OFF) { A.looks = 0; pthread_mutex_unlock(&allLock); return NULL; }
    pthread_mutex_unlock(&allLock);
    for (int i = 0; i < 3 && r != 1; i++) { r = look(); if (r == 1) allHeard(1); else nord_next(ALL); }
    if (r != 1) { const int net = r < 0 || internet(); pthread_mutex_lock(&allLock); down(r < 0 ? NORD_REFUSED : net ? NORD_NO_ANSWER : NORD_NO_INTERNET); pthread_mutex_unlock(&allLock); }
    pthread_mutex_lock(&allLock);
    if (r == 1 && !A.called && A.state != NORD_DOWN) { A.looks = 0; pthread_mutex_unlock(&allLock); return NULL; }
    if (!A.called) {
      struct timespec t;
      clock_gettime(CLOCK_REALTIME, &t);
      t.tv_sec += WAIT[turns < 4 ? turns : 4]; turns++;
      pthread_cond_timedwait(&allCall, &allLock, &t);
    }
    pthread_mutex_unlock(&allLock);
  }
}
static void begin(void) {                // with allLock
  A.fails = A.refused = 0; A.lastOk = msNow(); A.seen[0] = 0;
  A.state = NORD_LOOKS; A.why = 0;
}
void nord_all(int on) {
  char what[120];
  int can = 1, login = 1;
  if (on) { can = net_via_able(what, sizeof what); login = nord_ready(); }
  pthread_mutex_lock(&allLock);
  if (A.want != on) {
    A.want = on; A.paused = 0;
    if (on) {
      // The door is shut first and the way looked for after: nothing gets out in between.
      net_all(&ALLWAY);
      begin();
      if (!can) down(NORD_CANT); else if (!login) down(NORD_NO_LOGIN); else call();
      printf("[nord] all of it: on\n");
    } else { A.state = NORD_OFF; net_all(NULL); pthread_cond_signal(&allCall); pthread_cond_broadcast(&allCame); printf("[nord] all of it: off\n"); }
    fflush(stdout);
  }
  pthread_mutex_unlock(&allLock);
}
void nord_all_pause(void) {
  pthread_mutex_lock(&allLock);
  if (A.want && !A.paused) {
    A.paused = 1; A.state = NORD_OFF; A.ups++;
    net_all(NULL); pthread_cond_signal(&allCall); pthread_cond_broadcast(&allCame);
    printf("[nord] all of it: left out until the next start, as asked\n"); fflush(stdout);
  }
  pthread_mutex_unlock(&allLock);
}
void nord_all_again(void) {
  const int login = nord_ready();
  pthread_mutex_lock(&allLock);
  if (A.want && A.why != NORD_CANT && (A.paused || A.state == NORD_DOWN || !login)) {
    A.paused = 0;
    net_all(&ALLWAY); begin(); if (login) call(); else down(NORD_NO_LOGIN);
  }
  pthread_mutex_unlock(&allLock);
}
int nord_all_paused(void) { int r; pthread_mutex_lock(&allLock); r = A.paused; pthread_mutex_unlock(&allLock); return r; }
int nord_all_state(int *why) { int r; pthread_mutex_lock(&allLock); r = A.state; if (why) *why = A.why; pthread_mutex_unlock(&allLock); return r; }
unsigned nord_all_ups(void) { unsigned r; pthread_mutex_lock(&allLock); r = A.ups; pthread_mutex_unlock(&allLock); return r; }
int nord_all_seen(char *country, unsigned size) { int r; pthread_mutex_lock(&allLock); snprintf(country, size, "%s", A.seen); r = A.seen[0] != 0; pthread_mutex_unlock(&allLock); return r; }
int nord_all_on(void) { int r; pthread_mutex_lock(&allLock); r = A.state != NORD_OFF; pthread_mutex_unlock(&allLock); return r; }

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
