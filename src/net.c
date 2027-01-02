#include "net.h"
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <dlfcn.h>
#include <time.h>
#include <unistd.h>

/* Local control of the current request. The state is never shared
 * between pollings: each thread gets its own ceiling and its cancel token. */
static _Thread_local long netLimitLocal;
static _Thread_local volatile int *netCancelLocal;
static _Thread_local int netLimitedLocal;
static _Thread_local int netCancelledLocal;
static _Thread_local long netBytesLocal;
static unsigned long netNowMs(void);

static long netLimitCurrent(void) {
  if (netLimitLocal > 0) return netLimitLocal;
  return net_ceiling > 0 ? net_ceiling : 0;
}

#ifdef __EMSCRIPTEN__
// ---------------------------------------------------------------- EMSCRIPTEN
// Network path of the Tizen target (WASM).
//
// WHY THE ONE BELOW CANNOT BE REUSED: the one below does dlopen of the device's
// libcurl. There is no dlopen in WebAssembly, and there is no libcurl to open.
// emcc compiles that code without complaint — dlfcn.h has stubs — and the only
// symptom is the login screen saying "sem fio para falar com o servidor".
//
// WHY SYNCHRONOUS XHR AND NOT emscripten_fetch: net_url_final needs the FINAL
// ADDRESS after the redirects, to tell a debrid link that leads to the file
// from one that leads to "downloading.mp4". emscripten_fetch does not expose
// that; XHR does, in responseURL. One mechanism, with headers, status, Range
// and final address, is simpler than two.
//
// Synchronous XHR BLOCKS the calling thread, which is exactly the contract of
// net_download ("BLOQUEIA — chamar de um fio proprio"). On worker threads it is
// fully supported; on the main thread the browser still serves it, with a
// console warning.
//
// CORS: IN A REGULAR BROWSER, THIS DOES NOT WORK AND IT IS NOT A DEFECT. The
// addon hosts, TMDB and Supabase do not send Access-Control-Allow-Origin for a
// file:// origin. Inside the .wgt Tizen waives the check for the addresses
// declared in <access origin="*"> in config.xml — and that is why the
// JavaScript fork works on the TV. To test in desktop Chrome you must start
// the browser with --disable-web-security or go through a proxy.
//
// timeout IS NOT HONORED: synchronous XHR forbids xhr.timeout (it throws
// InvalidAccessError). The `segundos` parameter is accepted and ignored; what
// cuts the wait is the browser.

#include <emscripten.h>

// Makes the request and returns a malloc buffer with the body (with an extra
// NUL at the end, for those who treat it as text). Writes the size in *tam and
// the HTTP status in *status. Returns 0 if the request did not even go out.
//
// `cabs` comes as a single string with one "Name: value" line per header,
// separated by \n, because passing a vector of pointers through EM_JS would
// cost more code than joining and splitting.
EM_JS(char *, nv_http, (const char *method, const char *url, const char *cabs,
                        const char *body_text, int *size, int *status,
                        char *urlFinal, int urlFinalSize,
                        char *etag, int etagSize), {
  var m = UTF8ToString(method), u = UTF8ToString(url);
  var xhr = new XMLHttpRequest();
  try {
    xhr.open(m, u, false);   // false = sincrono
  } catch (e) { return 0; }
  // Reads the response as RAW text, byte by byte. responseType='arraybuffer' is
  // forbidden in synchronous XHR on the main thread, and the same function
  // serves both sides; this charset trick delivers the bytes intact in either.
  try { xhr.overrideMimeType("text/plain; charset=x-user-defined"); } catch (e) {}
  if (cabs) {
    UTF8ToString(cabs).split("\n").forEach(function (line) {
      var i = line.indexOf(":");
      if (i <= 0) return;
      try {
        xhr.setRequestHeader(line.slice(0, i).trim(), line.slice(i + 1).trim());
      } catch (e) {}
    });
  }
  try {
    xhr.send(body_text ? UTF8ToString(body_text) : null);
  } catch (e) { return 0; }

  if (status) HEAP32[status >> 2] = xhr.status;
  if (urlFinal && urlFinalSize > 0) {
    stringToUTF8(xhr.responseURL || "", urlFinal, urlFinalSize);
  }
  // RESPONSE header, for net_download_etag. getResponseHeader returns null when
  // the server did not send the header (or when CORS hides it); in both cases
  // the empty string is the right answer for the caller.
  if (etag && etagSize > 0) {
    stringToUTF8(xhr.getResponseHeader("etag") || "", etag, etagSize);
  }

  var s = xhr.responseText || "";
  var n = s.length;
  var p = _malloc(n + 1);
  if (!p) return 0;
  for (var i = 0; i < n; i++) HEAPU8[p + i] = s.charCodeAt(i) & 0xff;
  HEAPU8[p + n] = 0;
  if (size) HEAP32[size >> 2] = n;
  return p;
});

_Thread_local long net_ceiling = 0;
// Destination of the final address of the next request (only
// net_download_span_st turns it on).
static _Thread_local char *netFinalDst;
static _Thread_local unsigned netFinalSize;

void net_prepare(void) { }   // there is no library to load

// Joins the header vector into a string with one line per header.
static char *joinCabs(const char *const *cab, const char *extra) {
  size_t total = 1;
  int k;
  char *s;
  if (!cab && !extra) return NULL;
  for (k = 0; cab && cab[k]; k++) total += strlen(cab[k]) + 1;
  if (extra) total += strlen(extra) + 1;
  s = (char *)malloc(total);
  if (!s) return NULL;
  s[0] = 0;
  if (extra) { strcat(s, extra); strcat(s, "\n"); }
  for (k = 0; cab && cab[k]; k++) { strcat(s, cab[k]); strcat(s, "\n"); }
  return s;
}

// Single listener for 401s — see net_notify_401 in the header.
static void (*notice401)(const char *url);
void net_notify_401(void (*f)(const char *url)) { notice401 = f; }

static char *request2(const char *method, const char *url, const char *const *cab,
                    const char *extraCab, const char *body_text,
                    long *size, int *status, char *etag, unsigned sizeEtag) {
  char *cabs, *bodyResp;
  int n = 0, http = 0;
  if (etag && sizeEtag) etag[0] = 0;
  if (status) *status = 0;
  if (!url || !*url) return NULL;
  cabs = joinCabs(cab, extraCab);
  bodyResp = nv_http(method, url, cabs, body_text, &n, &http,
                      netFinalDst, (int)netFinalSize, etag, (int)sizeEtag);
  free(cabs);
  if (status) *status = http;
  if (http == 401 && notice401) notice401(url);
  if (!bodyResp) { char sec[120];
    printf("[net] failed at %s\n", net_url_public(url, sec, sizeof sec));
    return NULL; }

  if (netCancelLocal && *netCancelLocal) {
    netCancelledLocal = 1;
    free(bodyResp);
    return NULL;
  }

  // CEILING: here it only CUTS, it does not interrupt.
  //
  // In libcurl the ceiling aborted the connection from inside the receiver, so a
  // server that ignores the Range stopped sending. Synchronous XHR has no such
  // cut point: when the call returns, the WHOLE body has already arrived. A
  // server that ignores the Range on a 20 GB file would download the 20 GB
  // before this line ran. It is recorded as a real limitation of this target,
  // not as a detail: if net_download_span starts hanging the app, this is it.
  if (net_ceiling > 0 && (long)n > net_ceiling) {
    n = (int)net_ceiling;
    bodyResp[n] = 0;
  }
  if (netLimitCurrent() > 0 && (long)n > netLimitCurrent()) {
    n = (int)netLimitCurrent();
    bodyResp[n] = 0;
    netLimitedLocal = 1;
  }
  netBytesLocal = n;

  // Same rule as the libcurl path: 4xx becomes NULL for whoever did NOT ask for
  // status, and the body is returned for whoever did — the PostgREST error body
  // is the only clue about which function or table was missing.
  if (http >= 400 && !status) {
    free(bodyResp);
    { char sec[120];
      printf("[net] HTTP %d at %s\n", http, net_url_public(url, sec, sizeof sec)); }
    fflush(stdout);
    return NULL;
  }
  if (size) *size = n;
  return bodyResp;
}

static char *ask_for(const char *method, const char *url, const char *const *cab,
                   const char *extraCab, const char *body_text,
                   long *size, int *status) {
  return request2(method, url, cab, extraCab, body_text, size, status, NULL, 0);
}

char *net_download_page(const char *url, int seconds, const char *const *cab, long max,
                        int *status, char *final, unsigned sizeFinal) {
  char *r;
  if (final && sizeFinal) final[0] = 0;
  net_ceiling = max;
  netFinalDst = final; netFinalSize = final ? sizeFinal : 0;
  r = net_download_st(url, seconds, cab, status);
  netFinalDst = NULL; netFinalSize = 0;
  net_ceiling = 0;
  return r;
}

char *net_download_etag(const char *url, int seconds, const char *const *cab,
                       int *status, char *etag, unsigned sizeEtag) {
  (void)seconds;
  return request2("GET", url, cab, NULL, NULL, NULL, status, etag, sizeEtag);
}

char *net_download_track_total(const char *url, int seconds, const char *const *cab,
                              const char *track, long *size, long long *total) {
  (void)url; (void)seconds; (void)cab; (void)track;
  if (size) *size = 0;
  if (total) *total = -1;
  return NULL;   // XHR does not expose Content-Range here; the hash is skipped
}

char *net_download(const char *url, int seconds) {
  (void)seconds;
  return ask_for("GET", url, NULL, NULL, NULL, NULL, NULL);
}

char *net_download_bin(const char *url, int seconds, long *size) {
  (void)seconds;
  return ask_for("GET", url, NULL, NULL, NULL, size, NULL);
}

char *net_download_with(const char *url, int seconds, const char *const *cab) {
  (void)seconds;
  return ask_for("GET", url, cab, NULL, NULL, NULL, NULL);
}

// See net.h. Without `status` for pedir2, which then already returns NULL on
// >= 400 and logs only the host (net_url_public) — the panel url goes in the
// body and never passes through here in a log.
char *net_post_bin(const char *url, int seconds, const char *body_text, long *size) {
  (void)seconds;
  return ask_for("POST", url, NULL, "Content-Type: text/plain", body_text ? body_text : "", size, NULL);
}

char *net_download_st(const char *url, int seconds, const char *const *cab,
                     int *status) {
  (void)seconds;
  return ask_for("GET", url, cab, NULL, NULL, NULL, status);
}

// ONE Range request (the chunked loop is net_download_span_st, at the end of
// the file). XHR does not deliver a cut body: a connection that closes before
// Content-Length is a network error and the body is gone — here there is never
// a "partial".
static char *spanOneTurn(const char *url, int seconds, long ini, long end_pos,
                          long *size, int *status, int *error,
                          char *final, unsigned sizeFinal) {
  char track[80];
  const char *cab[2];
  char *r;
  int st = 0;
  (void)seconds;
  if (error) *error = 0;
  if (final && sizeFinal) final[0] = 0;
  snprintf(track, sizeof track, "Range: bytes=%ld-%ld", ini, end_pos);
  cab[0] = track; cab[1] = NULL;
  net_ceiling = end_pos - ini + 1;
  netFinalDst = final; netFinalSize = final ? sizeFinal : 0;
  r = ask_for("GET", url, cab, NULL, NULL, size, &st);
  netFinalDst = NULL; netFinalSize = 0;
  net_ceiling = 0;
  if (status) *status = st;
  // With `status` pedir returns the error body; here the body is only valid on
// 2xx.
  if (r && (st < 200 || st >= 300)) {
    char sec[120];
    printf("[net] HTTP %d at %s\n", st, net_url_public(url, sec, sizeof sec));
    fflush(stdout);
    free(r); r = NULL;
    if (size) *size = 0;
  }
  return r;
}

char *net_post(const char *url, int seconds, const char *const *cab,
                  const char *body_text) {
  return net_post_st(url, seconds, cab, body_text, NULL);
}

// DELETING is a real verb here, and not a POST with an empty body: Trakt
// removes an item from the resume bar by DELETE /sync/playback/:id, and answers
// 404 to a POST on the same URL. See trakt_playback_remove.
char *net_erase(const char *url, int seconds, const char *const *cab,
                  int *status) {
  char *r;
  (void)seconds;
  r = ask_for("DELETE", url, cab, NULL, NULL, NULL, status);
  // 204 without a body is the NORMAL response of an accepted DELETE. Returning
  // NULL there would make the caller read success as a transport failure.
  if (!r && status && *status > 0) return strdup("");
  return r;
}

char *net_post_st(const char *url, int seconds, const char *const *cab,
                     const char *body_text, int *status) {
  int hasCt = 0, k;
  char *r;
  (void)seconds;
  // JSON is the default (Supabase, Trakt); whoever sends their own Content-Type
  // (Real-Debrid wants form-urlencoded) does not get a second one.
  for (k = 0; cab && cab[k]; k++)
    if (!strncasecmp(cab[k], "Content-Type:", 13)) hasCt = 1;
  r = ask_for("POST", url, cab, hasCt ? NULL : "Content-Type: application/json",
            body_text ? body_text : "", NULL, status);
  // A TRANSPORT failure is still NULL; a 4xx body is returned. A POST that
  // answered with an empty body returns "" and not NULL, as in the other path.
  if (!r && status && *status > 0) return strdup("");
  return r;
}

int net_url_final(const char *url, int seconds, char *dst, unsigned size) {
  const char *cab[2];
  char *body_text;
  int n = 0, http = 0;
  char *cabs;
  (void)seconds;
  if (!url || !*url || !dst || size == 0) return 0;
  dst[0] = 0;
  // A tiny chunk instead of HEAD, for the same reason as the other path: debrid
  // servers answer HEAD with 405 or lie about the redirect, but they honor
  // Range.
  cab[0] = "Range: bytes=0-64"; cab[1] = NULL;
  cabs = joinCabs(cab, NULL);
  body_text = nv_http("GET", url, cabs, NULL, &n, &http, dst, (int)size, NULL, 0);
  free(cabs);
  free(body_text);
  return dst[0] ? 1 : 0;
}

// Synchronous XHR cannot be interrupted: it only refuses to start.
int net_url_final_cancel(const char *url, int seconds, char *dst, unsigned size,
                         volatile int *cancelled) {
  if (cancelled && *cancelled) return 0;
  return net_url_final(url, seconds, dst, size);
}

// THROUGHPUT ON TIZEN (see net_measure_throughput in net.h). Synchronous XHR only
// returns when the whole body has arrived, so there are no "bytes per second"
// from inside one response: they are Range requests in CHUNKS, timed one by
// one, with the body discarded in the JavaScript itself (only the size crosses
// into C — nothing goes into the WASM heap).
//
// The chunk starts at 1 MB and doubles while it comes back in under 0.7 s, up
// to 8 MB: a small chunk on a fast network would measure the round trip of each
// request more than the throughput; a large chunk on a slow network would
// overshoot the window with no way to cut (synchronous XHR has no deadline or
// abort). Each chunk becomes as many samples as whole seconds it took (at
// least one), all with its rate — and that is the closest equivalent of "one
// sample per second".
//
// Same limitation already written in pedir2: a server that IGNORES the Range
// sends the whole file, and the call only returns afterward. The debrid CDNs
// honor Range; if one does not, the test hangs its thread until the browser
// gives up.
EM_JS(int, nv_http_count, (const char *url, const char *cabs, double ini,
                            double end_pos, int *status, char *urlFinal,
                            int urlFinalSize), {
  var xhr = new XMLHttpRequest();
  HEAP32[status >> 2] = 0;
  try { xhr.open("GET", UTF8ToString(url), false); } catch (e) { return -1; }
  try { xhr.overrideMimeType("text/plain; charset=x-user-defined"); } catch (e) {}
  if (cabs) {
    UTF8ToString(cabs).split("\n").forEach(function (line) {
      var i = line.indexOf(":");
      if (i <= 0) return;
      try {
        xhr.setRequestHeader(line.slice(0, i).trim(), line.slice(i + 1).trim());
      } catch (e) {}
    });
  }
  try { xhr.setRequestHeader("Range", "bytes=" + ini + "-" + end_pos); } catch (e) {}
  try { xhr.send(null); } catch (e) { return -1; }
  HEAP32[status >> 2] = xhr.status;
  if (urlFinal && urlFinalSize > 0) stringToUTF8(xhr.responseURL || "", urlFinal, urlFinalSize);
  var s = xhr.responseText || "";
  return s.length;
});

int net_measure_throughput(const char *url, const char *const *cab, int seconds,
                     long start, long long maxBytes, volatile int *cancelled,
                     int *kbps, int nMax, NetThroughput *res,
                     char *final, unsigned sizeFinal) {
  char *cabs;
  char current[4096];
  unsigned long t0, window, spent = 0;
  long long pos = start > 0 ? start : 0, total = 0, chunk = 1024LL * 1024LL;
  int nSec = 0, first = 1;
  if (res) memset(res, 0, sizeof *res);
  if (final && sizeFinal) final[0] = 0;
  if (!url || !*url) { if (res) res->error = 2; return 0; }
  if (seconds < 1) seconds = 1;
  window = (unsigned long)seconds * 1000UL;
  snprintf(current, sizeof current, "%s", url);
  cabs = joinCabs(cab, NULL);
  t0 = netNowMs();
  while (spent < window && (maxBytes <= 0 || total < maxBytes)) {
    unsigned long a = netNowMs(), dt;
    int st = 0, n, k, reps;
    char fin[4096];
    if (cancelled && *cancelled) { if (res) res->cancelled = 1; break; }
    fin[0] = 0;
    n = nv_http_count(current, cabs, (double)pos, (double)(pos + chunk - 1), &st,
                       fin, (int)sizeof fin);
    dt = netNowMs() - a;
    if (res) res->status = st;
    if (first && final && sizeFinal) snprintf(final, sizeFinal, "%s", fin);
    if (n < 0 || st == 0) { if (res) res->error = -1; break; }
    if (st < 200 || st >= 300 || n == 0) break;
    if (first && res) res->waitMs = dt;
    first = 0;
    // The following chunks go straight to the final address: without paying for
    // the addon's redirect again on every chunk.
    if (fin[0]) snprintf(current, sizeof current, "%s", fin);
    total += n;
    pos += n;
    spent = netNowMs() - t0;
    reps = (int)(dt / 1000UL);
    if (reps < 1) reps = 1;
    for (k = 0; k < reps && kbps && nSec < nMax; k++)
      kbps[nSec++] = (int)((long long)n * 8 / (long long)(dt > 0 ? dt : 1));
    if (st == 200) break;              // Range ignored: the whole file came
    if ((long long)n < chunk) break;  // the file ended
    if (dt < 700UL && chunk < 8LL * 1024LL * 1024LL) chunk *= 2;
  }
  free(cabs);
  if (res) {
    res->bytes = total;
    res->ms = spent;
    if (cancelled && *cancelled) res->cancelled = 1;
  }
  if (res && res->cancelled) return 0;
  return nSec;
}

int net_stream(const char *url, const char *const *cab, long long from, long long to,
               unsigned long stallMs, int (*take)(void *, const char *, size_t),
               int (*stop)(void *), void *u, NetStream *res, char *final, unsigned sizeFinal) {
  (void)url; (void)cab; (void)from; (void)to; (void)stallMs; (void)take; (void)stop; (void)u;
  if (res) *res = (NetStream){ .error = -1, .total = -1 };   // the browser hands over whole answers only
  if (final && sizeFinal) final[0] = 0;
  return 0;
}
void net_via(const NetVia *v) { (void)v; }
void net_check_start(const char *roots, int proven) { (void)roots; (void)proven; }   // the browser checks
void net_check(int on) { (void)on; }
int  net_check_state(void) { return NET_CHECK_ON; }
int  net_check_proven(void) { return 1; }
int  net_servers(NetServer *out, int max) { (void)out; (void)max; return 0; }
unsigned net_servers_version(void) { return 0; }
void net_server_allow(const char *host, int yes) { (void)host; (void)yes; }
int  net_refused(const char *url) { (void)url; return 0; }
int  net_via_status(void) { return 0; }
void net_all(const NetAll *a) { (void)a; }
void net_straight(int on) { (void)on; }
int  net_is_home(const char *url) { (void)url; return 0; }
int  net_ask(const char *method, const char *url, int seconds, const char *const *headers, const char *body, size_t nBody, size_t max, NetAnswer *a) {
  (void)method; (void)url; (void)seconds; (void)headers; (void)body; (void)nBody; (void)max;
  memset(a, 0, sizeof *a); a->error = -1;
  return 0;
}
int  net_via_able(char *what, unsigned size) { snprintf(what, size, "a browser"); return 0; }

#else

// libcurl code of the last request of THIS thread (0 = transport ok). Only
// net_download_span_st reads it: the rest of the module keeps returning NULL
// and logging.
static _Thread_local int netCurlLocal;
// Destination of the final address of the next request (only
// net_download_span_st turns it on).
static _Thread_local char *netFinalDst;
static _Thread_local unsigned netFinalSize;
// 1 = the current request accepts a CUT body (a 206 that closed before the
// end): only spanOneTurn turns it on. See the note there.
static _Thread_local int netPartialOk;

// libcurl constants written by hand: there is no curl.h in the device SDK, and
// pulling in the whole header for half a dozen numbers does not pay off. The
// values have been stable forever (CURLOPTTYPE_OBJECTPOINT = 10000 etc).
#define OPT_URL             10002
#define OPT_WRITEFUNCTION   20011
#define OPT_WRITEDATA       10001
#define OPT_TIMEOUT            13
#define OPT_FOLLOWLOCATION     52
#define OPT_SSL_VERIFYPEER     64
#define OPT_SSL_VERIFYHOST     81
#define OPT_USERAGENT       10018
#define OPT_ACCEPT_ENCODING 10102
#define OPT_NOSIGNAL          99
#define OPT_HTTPHEADER      10023
#define OPT_NOBODY             44
#define OPT_RANGE           10007
#define OPT_BUFFERSIZE         98
#define INFO_URL_FINAL    1048577
#define OPT_POSTFIELDS      10015
#define OPT_POSTFIELDSIZE      60
#define OPT_POST               47
// CURLOPT_CUSTOMREQUEST. Numeric like the others: this layer opens libcurl by
// dlopen and never includes curl.h, so the constants are transcribed.
#define OPT_CUSTOMREQUEST   10036
// CURLINFO_RESPONSE_CODE = CURLINFO_LONG (0x200000) + 2.
#define INFO_RESPONSE_CODE   2097154
// RESPONSE headers. Only net_download_etag asks for them; see the note there.
#define OPT_HEADERFUNCTION  20079
#define OPT_HEADERDATA      10029
// CURLOPT_MAXCONNECTS: size of the handle's connection cache. See takeHandle.
#define OPT_MAXCONNECTS        71
// Deadlines in milliseconds (7.16.2+), so the second attempt fits in what is
// left of the request's deadline. See net_download_inner2.
#define OPT_TIMEOUT_MS        155
#define OPT_CONNECTTIMEOUT_MS 156
// Progress watchdog (7.32+): NOPROGRESS=0 turns on XFERINFOFUNCTION.
#define OPT_NOPROGRESS         43
#define OPT_XFERINFOFUNCTION 20219
#define OPT_XFERINFODATA     10057
// TCP keepalive (7.25+) on the connections kept in the handle's cache.
#define OPT_TCP_KEEPALIVE     213
#define OPT_TCP_KEEPIDLE      214
#define OPT_TCP_KEEPINTVL     215
// CURLINFO_NUM_CONNECTS = CURLINFO_LONG + 26: 0 = the request went over a
// REUSED connection. Only for the failure log.
#define INFO_NUM_CONNECTS  2097178
// An HTTPS proxy (7.52+), see net_via. INFO_HTTP_CONNECTCODE = CURLINFO_LONG + 22: what the
// proxy answered to being asked for the host.
#define OPT_PROXY           10004
#define OPT_NOPROXY         10177
#define OPT_HTTPPROXYTUNNEL    61
#define OPT_HTTPPROXYPORT      59
#define OPT_PROXYTYPE         101
#define OPT_PROXYUSERNAME   10175
#define OPT_PROXYPASSWORD   10176
#define OPT_PROXY_CAINFO    10246
#define OPT_PROXY_VERIFYPEER  248
#define OPT_PROXY_VERIFYHOST  249
#define INFO_HTTP_CONNECTCODE 2097174
#define OPT_CAINFO          10065
#define INFO_SSL_VERIFYRESULT 2097165
static _Thread_local NetVia netViaLocal;
static _Thread_local int netViaSaid;
static const NetAll *volatile netAll;        // everybody's way, or NULL
static volatile int netAllTurn;              // another number: connections of before are not for now
static _Thread_local int netStraight, netTurnLocal;
#define INFO_REDIRECT_URL     1048607

// Single listener for 401s — see net_notify_401 in the header. (The
// Emscripten branch has its own definition, because the two sides of the #ifdef
// compile separately.)
static void (*notice401)(const char *url);
void net_notify_401(void (*f)(const char *url)) { notice401 = f; }

static void *(*curl_init)(void);
static int   (*curl_setopt)(void *, int, ...);
static int   (*curl_perform)(void *);
static void  (*curl_cleanup)(void *);
static int   (*curl_global)(long);
static void *(*slist_append)(void *, const char *);
static void  (*slist_free)(void *);
static int   (*curl_getinfo)(void *, int, ...);
static void  (*curl_reset)(void *);
static int    ready;

// ONE HANDLE PER THREAD, REUSED, and not a new one per request.
//
// Each `curl_easy_init` + `perform` + `cleanup` opened a NEW connection: DNS +
// TCP + TLS handshake on a 2019 CPU, for every image and every API call.
// MEASURED on the LG with the TV's own curl, same URL, new connection x
// reused: metahub (poster) 190 -> 27 ms, cinemeta 212 -> 40 ms, image.tmdb.org
// 875 -> 176 ms. The handshake alone costs 150-200 ms (trakt, cinemeta,
// metahub) and ~500 ms on tmdb — on a 20 KB image, 80% of the time was opening
// the connection.
//
// libcurl's connection and DNS cache lives INSIDE the easy handle; throwing the
// handle away on every request threw both away. One handle per thread (pthread
// key, destroyed when the thread dies) keeps the connections open between
// requests of the same thread without sharing anything between threads —
// `curl_easy_*` cannot be used by two threads at the same time, and this way it
// never is. `curl_easy_reset` clears the previous request's options and
// PRESERVES connections, DNS and TLS sessions.
//
// Bonus: `curl_easy_cleanup` was where OpenSSL 1.0 died (see prepareOpenSSL);
// now it only runs at the end of the thread.
static pthread_key_t handleKey;
static pthread_once_t handleOne = PTHREAD_ONCE_INIT;
static void handleRelease(void *c) { if (c && curl_cleanup) curl_cleanup(c); }
static void handleCreateKey(void) { pthread_key_create(&handleKey, handleRelease); }
// HOW MANY CONNECTIONS EACH THREAD KEEPS. The libcurl default is 5, and an art
// thread talks to more hosts than that in a single round: metahub, TMDB's api
// and image, Trakt's api and media, tv.apple.com and mzstatic, Kitsu. With 5
// the LRU closes precisely the connection that will be used for the next
// title, and the reuse turns into a new connection again. 10 covers the art
// hosts of one round; there are 4 art threads on the LG (40 idle sockets in the
// worst case, a few KB of TLS state each), and the server closes whatever sits
// idle.
#define NET_CONNECTIONS_BY_THREAD 10L

// A TOO-IDLE CONNECTION IS NOT REUSED (24/09/2026).
//
// A connection kept in the cache can die WITHOUT WARNING: the router's NAT
// forgets the entry, the server vanishes, the TV's Wi-Fi switches channel.
// Without a FIN or RST libcurl has no way to know — its check is "did the
// socket become readable?" — and it sends the request through it. Nobody
// answers, and the request waits the WHOLE deadline (curl 28).
// tests/net_stop.sh reproduces it: 4 s deadline, 4 s wait, NULL.
//
// MEASURED on the C9 with the TV's own curl (same libcurl 7.53.1), mzstatic
// reused after 1, 20, 45, 90, 150 and 300 s idle: reused connection
// (num_connects=0) is 30-40 ms in all. That is, on THIS network this does not
// explain the Apple art's curl 28; it is cheap defense for the others (and for
// the C9 with another router). The limit is per HOST, and not per handle: an
// art thread talks to TMDB all the time and to mzstatic now and then, and the
// mzstatic connection ages while the handle keeps being used. An old host
// discards the WHOLE handle (libcurl 7.53 has no CURLOPT_MAXAGE_CONN, and
// FRESH_CONNECT would leave the old one in the cache for the next request to
// pick). It costs one handshake per host after a pause; an art burst, which is
// where the reuse pays off, never pauses that long.
// NUVIO_REDE_OCIOSO_MS changes the limit (0 = no limit, as before).
#define NET_IDLE_DEFAULT_MS 20000UL
static unsigned long idleMaxMs = NET_IDLE_DEFAULT_MS;
#define NET_HOSTS_BY_THREAD 16
typedef struct { char h[96]; unsigned long ms; } UseHost;
static _Thread_local UseHost useHost[NET_HOSTS_BY_THREAD];

// "https://a.b:443" from "https://a.b:443/x?y". No scheme = empty.
static void hostDaUrl(const char *u, char *h, size_t n) {
  const char *p = u ? strstr(u, "://") : NULL;
  size_t k;
  h[0] = 0;
  if (!p || n == 0) return;
  p += 3;
  k = (size_t)(p - u) + strcspn(p, "/?#");
  if (k >= n) k = n - 1;
  memcpy(h, u, k);
  h[k] = 0;
}
static void hostsForget(void) { memset(useHost, 0, sizeof useHost); }
static void hostUsed(const char *url, unsigned long now) {
  char h[96];
  int i, old = 0;
  hostDaUrl(url, h, sizeof h);
  if (!h[0]) return;
  for (i = 0; i < NET_HOSTS_BY_THREAD; i++) {
    if (!strcmp(useHost[i].h, h)) { useHost[i].ms = now; return; }
    if (useHost[i].ms < useHost[old].ms) old = i;
  }
  snprintf(useHost[old].h, sizeof useHost[old].h, "%s", h);
  useHost[old].ms = now;
}
// 1 = the thread has already talked to this host and the kept connection has
// been idle for longer than the limit.
static int hostIdle(const char *url, unsigned long now) {
  char h[96];
  int i;
  if (!idleMaxMs) return 0;
  hostDaUrl(url, h, sizeof h);
  if (!h[0]) return 0;
  for (i = 0; i < NET_HOSTS_BY_THREAD; i++)
    if (useHost[i].ms && !strcmp(useHost[i].h, h))
      return now - useHost[i].ms > idleMaxMs;
  return 0;
}

static void *takeHandle(const char *url) {
  void *c;
  if (!curl_reset) return curl_init();     // libcurl without reset: as before
  pthread_once(&handleOne, handleCreateKey);
  c = pthread_getspecific(handleKey);
  if (c && (hostIdle(url, netNowMs()) || netTurnLocal != netAllTurn)) {
    curl_cleanup(c);
    pthread_setspecific(handleKey, NULL);
    hostsForget();
    c = NULL;
  }
  netTurnLocal = netAllTurn;
  if (c) curl_reset(c);
  else {
    c = curl_init();
    if (c) pthread_setspecific(handleKey, c);
  }
  // After the reset: curl_easy_reset takes MAXCONNECTS back to the default.
  if (c) curl_setopt(c, OPT_MAXCONNECTS, NET_CONNECTIONS_BY_THREAD);
  return c;
}
// RETURNS ONLY A CLEAN CONNECTION (23/09/2026). A transfer that did not end
// well — error, deadline exceeded, or the DELIBERATE CUT of the ceiling/Range
// (curl 23) — discards the whole handle, and with it the connection: on the C9
// cards appeared with the art of ANOTHER title with the reuse on, and they
// vanished with it off. The suspicion is the TV's libcurl 7.53.1 returning to
// the cache a connection with the remainder of the aborted response, which
// comes out on the next request. A complete download is still reused (that is
// the gain of 0.5-0.8 s per image). A connection that stays notes the host (and
// the one at the end of the redirects) for the idle limit.
static void releaseHandleR(void *c, int r, const char *url) {
  if (!curl_reset) { curl_cleanup(c); return; }
  if (r != 0) {
    curl_cleanup(c);
    pthread_setspecific(handleKey, NULL);
    hostsForget();
    return;
  }
  { unsigned long now = netNowMs();
    char *end_pos = NULL;
    hostUsed(url, now);
    if (curl_getinfo && !curl_getinfo(c, INFO_URL_FINAL, &end_pos) && end_pos) hostUsed(end_pos, now); }
}

// OPTIONS OF EVERY REQUEST, with the deadline in ms.
//
// CONNECTTIMEOUT: DNS + TCP + TLS on a new connection take 0.14-0.7 s on the C9
// (the TV's curl, mzstatic). The libcurl default is to wait up to the whole
// deadline, and the resolution is c-ares (the TV's curl -V: AsynchDNS, c-ares
// 1.12; resolv.conf points to connman's 127.0.0.1), which by its default only
// resends an unanswered query after 5 s — with a 6 s deadline, a lost query
// would be curl 28 (c-ares default, NOT measured on the TV). Half the deadline,
// between 2 and 5 s, leaves the rest for the second attempt
// (net_download_inner2).
// KEEPALIVE: probes the idle connection in the cache every 15 s, which keeps
// the NAT entry alive and makes a dead one error on the socket (libcurl
// discards it without trying to send anything through it).
void net_via(const NetVia *v) { if (v) netViaLocal = *v; else memset(&netViaLocal, 0, sizeof netViaLocal); netViaSaid = 0; }
int  net_via_status(void) { return netViaSaid; }
static void viaOptions(void *c) {
  const NetVia *v = &netViaLocal;
  if (!v->host[0]) return;
  curl_setopt(c, OPT_PROXY, v->host);
  curl_setopt(c, OPT_NOPROXY, "");                  // for every host, whatever the environment says
  curl_setopt(c, OPT_PROXYTYPE, (long)2);          // CURLPROXY_HTTPS
  curl_setopt(c, OPT_HTTPPROXYPORT, (long)v->port);
  curl_setopt(c, OPT_HTTPPROXYTUNNEL, (long)1);    // also for plain http: the proxy only passes bytes on
  curl_setopt(c, OPT_PROXYUSERNAME, v->user);
  curl_setopt(c, OPT_PROXYPASSWORD, v->word);
  curl_setopt(c, OPT_PROXY_CAINFO, v->roots);
  curl_setopt(c, OPT_PROXY_VERIFYPEER, (long)1);
  curl_setopt(c, OPT_PROXY_VERIFYHOST, (long)2);
  curl_setopt(c, OPT_CONNECTTIMEOUT_MS, (long)8000);   // two handshakes, one of them abroad
}
static void viaHeard(void *c) {
  long code = 0;
  if (!netViaLocal.host[0]) return;
  if (curl_getinfo) curl_getinfo(c, INFO_HTTP_CONNECTCODE, &code);
  if (code) netViaSaid = (int)code;                // a kept connection is not asked for again
}
// --- who is at the other end (net.h)
#define SERVERS 32
#ifndef NOT_BEFORE
#define NOT_BEFORE 1798675200L     // 2026-12-31: a clock before this version was made is wrong
#endif
#define CANT_AFTER 4               // servers that fail before one ever passed
static pthread_mutex_t whoLock = PTHREAD_MUTEX_INITIALIZER;
static NetServer who[SERVERS];
static int nWho;
static unsigned whoVersion = 1;
static char whoRoots[512];
static int whoOff, whoProven, whoCant, whoStarted, whoNoList;

// "a.b:8443" of "https://x:y@a.b:8443/c", in small letters; "" without one.
static void serverOf(const char *url, char *dst, size_t size) {
  const char *h = url ? strstr(url, "://") : NULL, *e, *at;
  size_t n;
  dst[0] = 0;
  if (!h) return;
  h += 3; e = h + strcspn(h, "/?#");
  for (at = h; at < e; at++) if (*at == '@') h = at + 1;
  n = (size_t)(e - h);
  if (n >= size) n = size - 1;
  for (size_t i = 0; i < n; i++) dst[i] = (char)(h[i] >= 'A' && h[i] <= 'Z' ? h[i] + 32 : h[i]);
  dst[n] = 0;
  if (n > 4 && !strcmp(dst + n - 4, ":443")) dst[n - 4] = 0;
}
static int whoAt(const char *host) {          // with the lock
  for (int i = 0; i < nWho; i++) if (!strcmp(who[i].host, host)) return i;
  return -1;
}
static void whoDrop(int i) { memmove(&who[i], &who[i + 1], (size_t)(--nWho - i) * sizeof who[0]); whoVersion++; }
static int whoState(void) {                   // with the lock
  if (whoOff) return NET_CHECK_OFF;
  if (!whoStarted || whoNoList) return NET_CHECK_NO_LIST;
  if (time(NULL) < NOT_BEFORE) return NET_CHECK_CLOCK;
  return whoCant ? NET_CHECK_CANT : NET_CHECK_ON;
}
void net_check_start(const char *roots, int proven) {
  FILE *f = fopen(roots, "r");
  long n = 0;
  if (f) { fseek(f, 0, SEEK_END); n = ftell(f); fclose(f); }
  pthread_mutex_lock(&whoLock);
  snprintf(whoRoots, sizeof whoRoots, "%s", roots);
  whoStarted = 1; whoNoList = n < 20000; whoProven = proven; whoCant = 0;
  n = whoState();
  pthread_mutex_unlock(&whoLock);
  printf("[net] servers are %s\n", n == NET_CHECK_ON ? "checked" : n == NET_CHECK_CLOCK ? "not checked: the clock is wrong" : n == NET_CHECK_OFF ? "not checked: turned off" : "not checked: no list to check with");
  fflush(stdout);
}
void net_check(int on) {
  pthread_mutex_lock(&whoLock);
  if (whoOff == on) { whoOff = !on; whoVersion++; if (!on) for (int i = nWho - 1; i >= 0; i--) if (!who[i].allowed) whoDrop(i); }
  pthread_mutex_unlock(&whoLock);
}
int net_check_state(void)  { int n; pthread_mutex_lock(&whoLock); n = whoState(); pthread_mutex_unlock(&whoLock); return n; }
int net_check_proven(void) { int n; pthread_mutex_lock(&whoLock); n = whoProven; pthread_mutex_unlock(&whoLock); return n; }
unsigned net_servers_version(void) { unsigned n; pthread_mutex_lock(&whoLock); n = whoVersion; pthread_mutex_unlock(&whoLock); return n; }
int net_servers(NetServer *out, int max) {
  int n;
  pthread_mutex_lock(&whoLock);
  n = nWho < max ? nWho : max;
  memcpy(out, who, (size_t)n * sizeof *out);
  pthread_mutex_unlock(&whoLock);
  return n;
}
int net_refused(const char *url) {
  char h[96];
  int i, why;
  serverOf(url, h, sizeof h);
  pthread_mutex_lock(&whoLock);
  i = whoAt(h);
  // Or it led to one that is.
  for (int k = 0; i < 0 && k < nWho; k++) if (!strcmp(who[k].from, h)) i = k;
  why = i >= 0 && !who[i].allowed ? who[i].why : 0;
  pthread_mutex_unlock(&whoLock);
  return why;
}
static int whoAdd(const char *host) {         // with the lock
  int i = whoAt(host);
  if (i >= 0) return i;
  if (nWho == SERVERS) {                      // the oldest one that nobody allowed
    for (i = 0; i < nWho && who[i].allowed; i++) {}
    if (i == nWho) return -1;
    whoDrop(i);
  }
  memset(&who[nWho], 0, sizeof who[0]);
  snprintf(who[nWho].host, sizeof who[0].host, "%s", host); snprintf(who[nWho].from, sizeof who[0].from, "%s", host);
  return nWho++;
}
void net_server_allow(const char *host, int yes) {
  int i;
  pthread_mutex_lock(&whoLock);
  i = yes ? whoAdd(host) : whoAt(host);
  if (i >= 0 && who[i].allowed != !!yes) {
    who[i].allowed = !!yes; whoVersion++;
    if (!yes && !who[i].why) whoDrop(i);
  }
  pthread_mutex_unlock(&whoLock);
}
static int whyOf(void *c, int r) {
  long v = 0;
  if (curl_getinfo) curl_getinfo(c, INFO_SSL_VERIFYRESULT, &v);      // OpenSSL's X509_V_ERR_*
  return v == 10 ? NET_WHY_EXPIRED : v == 9 ? NET_WHY_EARLY : v == 18 || v == 19 ? NET_WHY_SELF : v == 2 || v == 20 || v == 21 ? NET_WHY_ISSUER :
         v == 62 || r == 51 || v <= 1 ? NET_WHY_NAME : NET_WHY_OTHER;
}
// Every request goes through here. `get`: it can be asked once more at another address.
static int performOne(void *c, const char *url, int get) {
  static const char *const WHY[] = { "", "its certificate has expired", "its certificate isn't valid yet", "its certificate is for another name", "nobody known vouches for its certificate", "it vouches for itself", "its certificate is no good" };
  char host[96], to[96], *last = NULL;
  long asked = 0;
  int i, r, on, why, isHttps;
  serverOf(url, host, sizeof host);
  pthread_mutex_lock(&whoLock);
  i = whoAt(host);
  on = whoState() == NET_CHECK_ON && !(i >= 0 && who[i].allowed);
  pthread_mutex_unlock(&whoLock);
#ifdef NV_MAC_VIDEO
  if (getenv("NV_FAKE_NORD") && netViaLocal.host[0]) on = 0;         // the pretend Nord answers for everybody
#endif
  if (on) {
    curl_setopt(c, OPT_CAINFO, whoRoots);
    curl_setopt(c, OPT_SSL_VERIFYPEER, (long)1);
    curl_setopt(c, OPT_SSL_VERIFYHOST, (long)2);
  }
  r = curl_perform(c);
  if (!on) return r;
  if (curl_getinfo) curl_getinfo(c, INFO_URL_FINAL, &last);
  serverOf(last && last[0] ? last : url, to, sizeof to);
  isHttps = !strncasecmp(last && last[0] ? last : url, "https:", 6);
  if (!r) {
    if (!isHttps) return r;
    pthread_mutex_lock(&whoLock);
    if (!whoProven) { whoProven = 1; whoVersion++; }
    i = whoAt(to);                            // it has put its certificate in order
    if (i >= 0 && !who[i].allowed) whoDrop(i);
    pthread_mutex_unlock(&whoLock);
    return r;
  }
  if (r == 77) {                              // the list itself can't be read
    pthread_mutex_lock(&whoLock); whoNoList = 1; whoVersion++; pthread_mutex_unlock(&whoLock);
    printf("[net] the list to check servers with can't be read: not checked\n"); fflush(stdout);
    curl_setopt(c, OPT_CAINFO, (char *)NULL);
    curl_setopt(c, OPT_SSL_VERIFYPEER, (long)0); curl_setopt(c, OPT_SSL_VERIFYHOST, (long)0);
    return curl_perform(c);
  }
  if (r != 60 && r != 51) return r;
  if (netViaLocal.host[0]) {                  // it was the proxy that failed, and nord.c says so
    if (curl_getinfo) curl_getinfo(c, INFO_HTTP_CONNECTCODE, &asked);
    if (!asked) return r;
  }
  why = whyOf(c, r);
  pthread_mutex_lock(&whoLock);
  i = whoAdd(to);
  on = i >= 0 && who[i].allowed;
  if (i >= 0) {
    if (!who[i].why || who[i].why != why || strcmp(who[i].from, host)) whoVersion++;
    who[i].why = why; snprintf(who[i].from, sizeof who[i].from, "%s", host);
  }
  if (!whoProven && !whoCant && nWho >= CANT_AFTER) {
    int n = 0;
    for (int k = 0; k < nWho; k++) n += !who[k].allowed && who[k].why != NET_WHY_NAME;
    if (n >= CANT_AFTER) {
      whoCant = on = 1; whoVersion++;
      for (int k = nWho - 1; k >= 0; k--) if (!who[k].allowed) whoDrop(k);
      printf("[net] no server has ever passed on this TV: not checked until the next start\n");
    }
  }
  pthread_mutex_unlock(&whoLock);
  if (!on) printf("[net] %s is refused: %s\n", to, WHY[why]);
  fflush(stdout);
  if (on && get) {                            // allowed, but an honest one led there
    char *there = last ? strdup(last) : NULL;
    if (there) curl_setopt(c, OPT_URL, there);
    curl_setopt(c, OPT_SSL_VERIFYPEER, (long)0); curl_setopt(c, OPT_SSL_VERIFYHOST, (long)0);
    r = curl_perform(c);
    free(there);
  }
  return r;
}

// --- everything another way (net.h)
void net_all(const NetAll *a) { netAll = a; netAllTurn++; }
void net_straight(int on) { netStraight = on; }
int net_is_home(const char *url) {
  char h[96];
  unsigned a, b, c, d;
  char more;
  serverOf(url, h, sizeof h);
  if (!h[0]) return 0;
#ifdef NV_MAC_VIDEO
  // The world of the tests is on this machine: the ports in NV_WORLD ("8080 8081") are out there.
  { const char *world = getenv("NV_WORLD"), *port = strrchr(h, ':');
    char want[16], have[200];
    if (world && port) {
      snprintf(want, sizeof want, " %.10s ", port + 1); snprintf(have, sizeof have, " %s ", world);
      if (strstr(have, want)) return 0;
    } }
#endif
  if (h[0] == '[') return !strncmp(h, "[::1]", 5) ? 2 : !strncmp(h, "[fe80:", 6) || !strncmp(h, "[fd", 3) || !strncmp(h, "[fc", 3);
  h[strcspn(h, ":")] = 0;
  if (!strcmp(h, "localhost")) return 2;
  if (sscanf(h, "%u.%u.%u.%u%c", &a, &b, &c, &d, &more) == 4)
    return a == 127 ? 2 : a == 10 || (a == 172 && b >= 16 && b < 32) || (a == 192 && b == 168) || (a == 169 && b == 254);
  { const size_t n = strlen(h);               // "nas", "nas.local": no name of the world
    return !strchr(h, '.') || (n > 6 && !strcmp(h + n - 6, ".local")) || (n > 4 && !strcmp(h + n - 4, ".lan")); }
}
static size_t nothing(void *d, size_t size, size_t count, void *u) { (void)d; (void)u; return size * count; }
// Where a server at home sends us on to: an add-on there often only knows the way to the file.
static char *leadsTo(const char *url) {
  void *c = curl_init();
  char *to = NULL;
  if (!c) return NULL;
  curl_setopt(c, OPT_URL, url);
  curl_setopt(c, OPT_WRITEFUNCTION, nothing);
  curl_setopt(c, OPT_NOSIGNAL, (long)1);
  curl_setopt(c, OPT_TIMEOUT_MS, (long)15000);
  curl_setopt(c, OPT_RANGE, "0-0");
  curl_setopt(c, OPT_SSL_VERIFYPEER, (long)0); curl_setopt(c, OPT_SSL_VERIFYHOST, (long)0);
  curl_setopt(c, OPT_NOPROXY, "*");
  if (!curl_perform(c) && curl_getinfo && !curl_getinfo(c, INFO_REDIRECT_URL, &to) && to) to = strdup(to); else to = NULL;
  curl_cleanup(c);
  return to;
}
// The one way out of this file.
static int perform(void *c, const char *url, int get) {
  const NetAll *all = netAll;
  const unsigned long t0 = netNowMs();
  char *to = NULL;
  int r = 5, home;                                 // CURLE_COULDNT_RESOLVE_PROXY: nothing was sent
  if (!all || netViaLocal.host[0] || netStraight) return performOne(c, url, get);
  home = net_is_home(url);
  if (home == 2) return performOne(c, url, get);
  for (int hops = 0; home && get && hops < 4; hops++) {
    char *next = leadsTo(to ? to : url);
    if (!next) break;
    free(to); to = next;
    home = net_is_home(to);
  }
  if (to) { curl_setopt(c, OPT_URL, to); url = to; }
  if (home) { curl_setopt(c, OPT_FOLLOWLOCATION, (long)0); r = performOne(c, url, get); free(to); return r; }
  for (int turn = 0; turn < 3; turn++) {
    NetVia v;
    long http = 0;
    memset(&v, 0, sizeof v);
    if (!all->give(&v)) { r = 5; break; }
    netViaLocal = v; netViaSaid = 0;
    viaOptions(c);
    r = performOne(c, url, get);
    viaHeard(c);
    memset(&netViaLocal, 0, sizeof netViaLocal); memset(&v, 0, sizeof v);
    if (curl_getinfo) curl_getinfo(c, INFO_RESPONSE_CODE, &http);
    if (netViaSaid == 407 || netViaSaid == 401) all->heard(-1);
    else if (!r || netViaSaid || http) { all->heard(1); break; }
    // Without an answer from the proxy nothing of the request has left: it can be asked again.
    // A kept connection that is dead says 52, 55 or 56, and a cut of our own 23 or 42: not its fault.
    else if (r == 5 || r == 7 || r == 28 || r == 35 || r == 60 || r == 77 || r == 97) all->heard(0);
    else break;
    if (r == 28 || netNowMs() - t0 > 12000) break;
  }
  free(to);
  return r;
}

static unsigned long connectionMs(unsigned long deadlineMs) {
  unsigned long m = deadlineMs / 2;
  if (m < 2000) m = 2000;
  if (m > 5000) m = 5000;
  return m < deadlineMs ? m : deadlineMs;
}
static void optionsCommon(void *c, unsigned long deadlineMs) {
  curl_setopt(c, OPT_TIMEOUT_MS, (long)deadlineMs);
  curl_setopt(c, OPT_CONNECTTIMEOUT_MS, (long)connectionMs(deadlineMs));
  // The app runs with threads; without NOSIGNAL libcurl uses alarms for the DNS
  // timeout and can bring down the whole process from a secondary thread.
  curl_setopt(c, OPT_NOSIGNAL, (long)1);
  curl_setopt(c, OPT_TCP_KEEPALIVE, (long)1);
  curl_setopt(c, OPT_TCP_KEEPIDLE, (long)15);
  curl_setopt(c, OPT_TCP_KEEPINTVL, (long)5);
  curl_setopt(c, OPT_SSL_VERIFYPEER, (long)0);     // perform() says otherwise
  curl_setopt(c, OPT_SSL_VERIFYHOST, (long)0);
  curl_setopt(c, OPT_USERAGENT, "Nuvio/1.0 (webOS)");
  viaOptions(c);
}

// PROGRESS WATCHDOG. libcurl calls this at least once per second during the
// transfer, whether a byte arrives or not.
//  - STALLED BODY: the response started and no new byte arrived in `stoppedMs`
//    — a connection dead in the middle of the body. Without this the request
//    waited the whole deadline; with it, it aborts (curl 42) and
//    net_download_inner2 repeats on a new connection with what is left of the
//    deadline. It only counts AFTER the first byte of the body: before it the
//    server may just be thinking (an addon catalog takes seconds to build).
//  - CANCELLATION: the receiver only saw the cancellation when a byte arrived;
//    a stalled connection never cancelled.
typedef struct {
  unsigned long lastMs, stoppedMs;
  long long watched;
  int stopped;
} Watchdog;
static int watch(void *u, long long dlTotal, long long dlNow,
                  long long ulTotal, long long ulNow) {
  Watchdog *v = (Watchdog *)u;
  unsigned long now = netNowMs();
  (void)dlTotal; (void)ulTotal; (void)ulNow;
  if (netCancelLocal && *netCancelLocal) { netCancelledLocal = 1; return 1; }
  if (dlNow > v->watched) { v->watched = dlNow; v->lastMs = now; return 0; }
  if (v->watched > 0 && v->stoppedMs && now - v->lastMs > v->stoppedMs) {
    v->stopped = 1;
    return 1;
  }
  return 0;
}
static unsigned long stoppedMsOf(unsigned long deadlineMs) {
  unsigned long m = deadlineMs / 3;
  if (m < 2000) m = 2000;
  if (m > 8000) m = 8000;
  return m;
}
static void enableWatchdog(void *c, Watchdog *v, unsigned long deadlineMs) {
  memset(v, 0, sizeof *v);
  v->stoppedMs = stoppedMsOf(deadlineMs);
  v->lastMs = netNowMs();
  curl_setopt(c, OPT_XFERINFOFUNCTION, watch);
  curl_setopt(c, OPT_XFERINFODATA, v);
  curl_setopt(c, OPT_NOPROGRESS, (long)0);
}

typedef struct { char *p; size_t n; } Bucket;

static char *net_download_inner(const char *url, int seconds, long *size,
                                 const char *const *cab);
static char *net_download_inner2(const char *url, int seconds, long *size,
                                  const char *const *cab, int *status,
                                  char *etag, unsigned sizeEtag);

// Where the response's ETag is noted, when someone asked for it.
typedef struct { char *dst; unsigned size; } HuntCab;
// Where the TOTAL size from a Content-Range header goes (net_download_track_total).
static _Thread_local long long *netTotalDst;

// libcurl delivers ONE header line per call, with the CRLF at the end. Only the
// ETag matters; returning fewer bytes than it received would abort the
// transfer, so the return is always the full size.
static size_t receiveCab(void *data, size_t size, size_t count, void *u) {
  HuntCab *c = (HuntCab *)u;
  const char *s = (const char *)data;
  size_t bytes = size * count, n;
  // "Content-Range: bytes 0-65535/1234567890": the part after the slash.
  if (netTotalDst && bytes > 14 && !strncasecmp(s, "content-range:", 14)) {
    const char *bar = memchr(s, '/', bytes);
    if (bar && bar[1] >= '0' && bar[1] <= '9') *netTotalDst = strtoll(bar + 1, NULL, 10);
  }
  if (c && c->dst && c->size > 1 && bytes > 5 && !strncasecmp(s, "etag:", 5)) {
    s += 5; bytes -= 5;
    while (bytes && (*s == ' ' || *s == '\t')) { s++; bytes--; }
    while (bytes && (s[bytes - 1] == '\r' || s[bytes - 1] == '\n' ||
                     s[bytes - 1] == ' ')) bytes--;
    n = bytes < (size_t)c->size - 1 ? bytes : (size_t)c->size - 1;
    memcpy(c->dst, s, n);
    c->dst[n] = 0;
  }
  return size * count;
}

// Optional byte ceiling for the next transfer; 0 = no ceiling. It exists
// because a server that IGNORES the Range header answers 200 with the whole
// file, and in that case the requested header limits nothing.
_Thread_local long net_ceiling = 0;

static size_t receive(void *data, size_t size, size_t count, void *u) {
  Bucket *b = (Bucket *)u;
  size_t bytes = size * count;
  long limit = netLimitCurrent();
  char *new_one;
  if (netCancelLocal && *netCancelLocal) {
    netCancelledLocal = 1;
    return 0;
  }
  if (limit > 0 && b->n >= (size_t)limit) {
    netLimitedLocal = 1;
    return 0;
  }
  if (limit > 0 && b->n + bytes > (size_t)limit) {
    bytes = (size_t)limit - b->n;
    netLimitedLocal = 1;
  }
  new_one = realloc(b->p, b->n + bytes + 1);
  if (!new_one) return 0;              // devolver 0 aborta a transferencia
  b->p = new_one;
  memcpy(b->p + b->n, data, bytes);
  b->n += bytes;
  b->p[b->n] = 0;
  return bytes;
}

// LOADING LIBCURL, ONLY ONCE AND WITH A LOCK.
//
// `curl_global_init` is NOT safe between threads — libcurl itself documents
// that. This used to be a simple flag, and while only discovery and two decode
// threads called it, the race almost never happened. When adding FOUR network
// threads for the arts, all starting at startup, it started to happen: two
// threads enter with `pronto == 0`, both do dlopen and both call
// curl_global_init at the same time. The global state gets corrupted and EVERY
// download starts to fail — catalogs, addons and arts all at once, which is
// exactly what the owner saw after the last deploy.
//
// The lock is static and without dynamic initialization on purpose: it must
// exist BEFORE the first thread, and a PTHREAD_MUTEX_INITIALIZER guarantees
// that without depending on anyone calling anything first.
static pthread_mutex_t openLock = PTHREAD_MUTEX_INITIALIZER;

// ---------------------------------------------------------------- OPENSSL 1.0
//
// OPENSSL 1.0 IS NOT SAFE BETWEEN THREADS ON ITS OWN, and this app uses it from
// a dozen of them. Whoever uses the library has to install two shims — a
// locking function and a thread-identity one — and libcurl's documentation says
// so in so many words. This app never installed them.
//
// MEASURED ON THE C9, and the trace leaves no doubt:
//   sk_is_sorted <- lh_delete <- RAND_poll <- ERR_remove_thread_state
//     <- libcurl (curl_easy_cleanup) <- net_download_inner2
//   SIGSEGV, SEGV_MAPERR
// ERR_remove_thread_state walks a GLOBAL OpenSSL hash table to clear the
// thread's error state, and libcurl calls it in every curl_easy_cleanup. With
// several threads closing handles at the same time, the table is corrupted.
//
// IT APPEARS WHEN THERE IS A LOT OF HTTPS AT THE SAME TIME, and that is why it
// stayed hidden so long: with the catalog cache warm, startup makes few
// connections. It took starting WITHOUT a cache — all the catalogs, Trakt, the
// collections and the arts at once — for the app to die within seconds.
//
// From OpenSSL 1.1 on the library locks itself and CRYPTO_num_locks does not
// even exist: that is why the absence of the symbol is not an error, it just
// means "not needed". Same on the Mac, where libcurl uses another TLS stack.
static pthread_mutex_t *sslLocks;
static int nSslLocks;

static void sslLock(int mode, int n, const char *fpath, int line) {
  (void)fpath; (void)line;
  if (!sslLocks || n < 0 || n >= nSslLocks) return;
  if (mode & 1)  pthread_mutex_lock(&sslLocks[n]);   /* 1 = CRYPTO_LOCK */
  else           pthread_mutex_unlock(&sslLocks[n]);
}

static unsigned long sslIdOfThread(void) {
  // The id must be unique per thread and fit in an unsigned long. pthread_self is
  // a pointer on this app's platforms; the cast is the recipe OpenSSL's own
  // documentation uses.
  return (unsigned long)(uintptr_t)pthread_self();
}

// Called with openLock held, only once.
static void prepareOpenSSL(void) {
  void *hc;
  int (*numLocks)(void);
  void (*setLocking)(void (*)(int, int, const char *, int));
  void (*setId)(unsigned long (*)(void));
  int i;
  static const char *names[] = { "libcrypto.so.1.0.0", "libcrypto.so.1.0.2",
                                 "libcrypto.so.10", "libcrypto.so.1",
                                 "libcrypto.so", NULL };
  if (sslLocks) return;
  hc = NULL;
  for (i = 0; names[i] && !hc; i++) hc = dlopen(names[i], RTLD_NOW);
  if (!hc) return;   // no separate libcrypto: nothing to do
  *(void **)(&numLocks)   = dlsym(hc, "CRYPTO_num_locks");
  *(void **)(&setLocking) = dlsym(hc, "CRYPTO_set_locking_callback");
  *(void **)(&setId)      = dlsym(hc, "CRYPTO_set_id_callback");
  if (!numLocks || !setLocking) return;   // 1.1+: it locks by itself
  nSslLocks = numLocks();
  if (nSslLocks < 1) return;
  sslLocks = (pthread_mutex_t *)malloc(sizeof(pthread_mutex_t) * (size_t)nSslLocks);
  if (!sslLocks) { nSslLocks = 0; return; }
  for (i = 0; i < nSslLocks; i++) pthread_mutex_init(&sslLocks[i], NULL);
  setLocking(sslLock);
  if (setId) setId(sslIdOfThread);
  printf("[net] OpenSSL 1.0 locked for %d regions\n", nSslLocks);
  fflush(stdout);
}

static int open_(void) {
  void *h;
  int r;
  // Quick lock-free read for the common case (already loaded). Writing an int is
  // atomic on the architectures this app runs on; what needs the lock is the
  // dlopen+global_init SEQUENCE, not the flag.
  // Only the RESULT (1 loaded, -1 failed for good) passes without the lock.
  // While a thread is still in dlopen+global_init the flag is -2, and whoever
  // arrives at that moment WAITS on the lock instead of returning "no network":
  // that is what used to happen — seven news threads starting together, the
  // first loaded libcurl and the other five failed immediately (measured in
  // tests/agenda_shot). At device startup the four art threads start the same
  // way.
  if (ready == 1 || ready == -1) return ready > 0;
  pthread_mutex_lock(&openLock);
  if (ready == 1 || ready == -1) { r = ready > 0; pthread_mutex_unlock(&openLock); return r; }
  ready = -2;
  h = dlopen("libcurl.so.5", RTLD_NOW);
  if (!h) h = dlopen("libcurl.so.4", RTLD_NOW);
  if (!h) h = dlopen("libcurl.4.dylib", RTLD_NOW);   // Mac
  if (!h) h = dlopen("libcurl.dylib", RTLD_NOW);
  if (!h) { printf("[net] no libcurl: %s\n", dlerror());
            ready = -1; pthread_mutex_unlock(&openLock); return 0; }
  *(void **)(&curl_init)    = dlsym(h, "curl_easy_init");
  *(void **)(&curl_setopt)  = dlsym(h, "curl_easy_setopt");
  *(void **)(&curl_perform) = dlsym(h, "curl_easy_perform");
  *(void **)(&curl_cleanup) = dlsym(h, "curl_easy_cleanup");
  *(void **)(&curl_global)  = dlsym(h, "curl_global_init");
  *(void **)(&slist_append) = dlsym(h, "curl_slist_append");
  *(void **)(&slist_free)   = dlsym(h, "curl_slist_free_all");
  *(void **)(&curl_getinfo) = dlsym(h, "curl_easy_getinfo");
  // THE REUSE NEVER WORKED UNTIL NOW (23/09/2026). takeHandle and soltarHandle
  // have existed since 5eb8bd2, but this dlsym did not: `curl_reset` stayed
  // NULL, and the "libcurl without reset: as before" branch created and
  // destroyed a handle per request — new connection, DNS and a full TLS
  // handshake on EVERY image and EVERY API call. MEASURED on the C9 with the
  // TV's curl (same libcurl 7.53.1): api.themoviedb.org 650-740 ms with a new
  // connection x 190-230 ms reused; image.tmdb.org w1280 1.14-1.19 s x 0.32 s.
  // Report 1669 matched the new-connection number: tmdb resolves 646 ms and
  // download 1116 ms per art.
  // REUSE ON, but only for a clean transfer (releaseHandleR).
  // NUVIO_REDE_REUSO=0 turns it off for good, to compare on a TV with a problem.
  { const char *r = getenv("NUVIO_REDE_REUSO");
    if (!(r && r[0] == '0')) *(void **)(&curl_reset) = dlsym(h, "curl_easy_reset"); }
  { const char *o = getenv("NUVIO_REDE_OCIOSO_MS");
    if (o && *o) idleMaxMs = strtoul(o, NULL, 10); }
  if (!curl_init || !curl_setopt || !curl_perform) {
    printf("[net] libcurl without the expected symbols\n");
    ready = -1;
    pthread_mutex_unlock(&openLock);
    return 0;
  }
  if (curl_global) curl_global(3 /* CURL_GLOBAL_DEFAULT */);
  // AFTER global_init and BEFORE releasing the lock: from here on any thread can
  // enter curl_easy_perform, and that is where OpenSSL starts to be used.
  prepareOpenSSL();
  ready = 1;
  pthread_mutex_unlock(&openLock);
  return 1;
}

void net_prepare(void) { open_(); }

int net_via_able(char *what, unsigned size) {
  typedef struct { int age; const char *version; unsigned num; const char *host; int features; const char *ssl; } Info;   // curl_version_info_data, its first fields
  const Info *(*ask)(int) = NULL;
  const Info *i;
  void *h;
  snprintf(what, size, "no libcurl");
  if (!open_()) return 0;
  h = dlopen("libcurl.so.5", RTLD_NOW);
  if (!h) h = dlopen("libcurl.so.4", RTLD_NOW);
  if (!h) h = dlopen("libcurl.4.dylib", RTLD_NOW);
  if (h) *(void **)(&ask) = dlsym(h, "curl_version_info");
  i = ask ? ask(0) : NULL;
  if (!i) { snprintf(what, size, "a libcurl that doesn't say what it can do"); return 0; }
  snprintf(what, size, "libcurl %s, %s", i->version ? i->version : "?", i->ssl ? i->ssl : "no TLS");
  return (i->features >> 21) & 1;                  // CURL_VERSION_HTTPS_PROXY
}

void net_leave(void) {
  fflush(stdout);
  _exit(0);
}

char *net_download_bin(const char *url, int seconds, long *size) {
  return net_download_inner(url, seconds, size, NULL);
}

char *net_download(const char *url, int seconds) {
  return net_download_inner(url, seconds, NULL, NULL);
}

// ONE Range request (the chunked loop is net_download_span_st, at the end of
// the file). Range is an ordinary header, so the existing path with headers
// serves.
//
// A REAL CEILING, and not just the header. MEASURED: a server that ignores the
// Range answers 200 with the WHOLE file — in the test 31 MB came for a 2 MB
// request. Without the ceiling, reading the header of a 20 GB movie would
// download the movie. The cut is in the receiver, so the connection dies at the
// limit instead of waiting for the end.
//
// A CUT BODY STAYS (#92): a 206 that closes before the Content-Length (curl 18,
// or 56 in the middle of the body) returns what came, with the code in *erro.
// Only whoever knows how to ask for the rest (the loop) turns this on; the rest
// of the module stays the same.
static char *spanOneTurn(const char *url, int seconds, long ini, long end_pos,
                          long *size, int *status, int *error,
                          char *final, unsigned sizeFinal) {
  char track[80];
  const char *cab[2];
  char *r;
  int st = 0;
  if (final && sizeFinal) final[0] = 0;
  snprintf(track, sizeof track, "Range: bytes=%ld-%ld", ini, end_pos);
  cab[0] = track; cab[1] = NULL;
  netCurlLocal = 0;
  net_ceiling = end_pos - ini + 1;
  netFinalDst = final; netFinalSize = final ? sizeFinal : 0;
  netPartialOk = 1;
  // With `status` interno2 returns the body of a 4xx (it is Supabase's contract);
  // here it is discarded, but the code stays with the caller.
  r = net_download_inner2(url, seconds, size, cab, &st, NULL, 0);
  netPartialOk = 0;
  netFinalDst = NULL; netFinalSize = 0;
  net_ceiling = 0;
  if (status) *status = st;
  if (error) *error = netCurlLocal;
  if (r && (st < 200 || st >= 300)) {
    char sec[120];
    printf("[net] HTTP %d at %s\n", st, net_url_public(url, sec, sizeof sec));
    fflush(stdout);
    free(r); r = NULL;
    if (size) *size = 0;
  }
  return r;
}

char *net_download_with(const char *url, int seconds, const char *const *cab) {
  return net_download_inner(url, seconds, NULL, cab);
}

char *net_download_st(const char *url, int seconds, const char *const *cab,
                     int *status) {
  return net_download_inner2(url, seconds, NULL, cab, status, NULL, 0);
}

char *net_download_page(const char *url, int seconds, const char *const *cab, long max,
                        int *status, char *final, unsigned sizeFinal) {
  char *r;
  if (final && sizeFinal) final[0] = 0;
  net_ceiling = max;
  netFinalDst = final; netFinalSize = final ? sizeFinal : 0;
  r = net_download_st(url, seconds, cab, status);
  netFinalDst = NULL; netFinalSize = 0;
  net_ceiling = 0;
  return r;
}

char *net_download_etag(const char *url, int seconds, const char *const *cab,
                       int *status, char *etag, unsigned sizeEtag) {
  return net_download_inner2(url, seconds, NULL, cab, status, etag, sizeEtag);
}

char *net_download_track_total(const char *url, int seconds, const char *const *cab,
                              const char *track, long *size, long long *total) {
  const char *cabs[24];
  char line[96];
  long long tot = -1;
  int n = 0, st = 0;
  char *r;
  if (size) *size = 0;
  if (total) *total = -1;
  for (; cab && cab[n] && n < 22; n++) cabs[n] = cab[n];
  snprintf(line, sizeof line, "Range: %s", track ? track : "bytes=0-0");
  cabs[n++] = line; cabs[n] = NULL;
  netTotalDst = &tot;
  // A server that ignores the Range would send the whole file.
  net_ceiling = 1L << 20;
  r = net_download_inner2(url, seconds, size, cabs, &st, NULL, 0);
  net_ceiling = 0;
  netTotalDst = NULL;
  if (r && st != 206) { free(r); r = NULL; if (size) *size = 0; }
  if (total) *total = tot;
  return r;
}

static char *net_download_inner(const char *url, int seconds, long *size,
                                 const char *const *cab) {
  return net_download_inner2(url, seconds, size, cab, NULL, NULL, 0);
}

// SECOND ATTEMPT ON A NEW CONNECTION (24/09/2026), only for a TRANSPORT failure
// that brought nothing — and only if there is deadline left. A connection that
// did not open in time (CONNECTTIMEOUT, see optionsCommon), refused, TLS that
// dropped midway, a reused connection that died without a response, and the
// stalled body (watchdog). What ALREADY cost the whole deadline does not
// repeat: the deadline belongs to the request, not to each attempt, and the
// caller still knows how long it will wait at most. A deliberate cut (ceiling,
// curl 23), cancellation and an HTTP error response never repeat.
static int worthRepeat(int r, const Watchdog *v, size_t bytes) {
  if (netCancelledLocal) return 0;
  if (r == 42) return v->stopped;            // vigia: corpo parado
  if (bytes > 0) return 0;
  return r == 7 || r == 28 || r == 35 || r == 52 || r == 55 || r == 56;
}

#ifdef NV_MAC_VIDEO
// THE PREVIEW ONLY (never in the TV's build): NV_FAKE_NET=http://127.0.0.1:PORT asks
// tools/preview/mock_addon.py what TMDB, metahub, Trakt and Cinemeta (a title's
// details only) and LG's Developer Mode would be asked.
static const char *fakeNet(const char *url, char *there, size_t size) {
  static const struct { const char *real, *fake; } TO[] = {
    { "https://api.themoviedb.org/3/", "/3/" }, { "https://image.tmdb.org/t/p/", "/t/p/" },
    { "https://images.metahub.space/", "/metahub/" }, { "https://api.trakt.tv/", "/trakt/" },
    { "https://api.seekr.tv/", "/seekr/" }, { "https://sprites.seekr.tv/", "/seekr/sheet/" },
    { "https://api.theintrodb.org/", "/introdb/" },
    { "https://developer.lge.com/secure/", "/devmode/" },
    { "https://v3-cinemeta.strem.io/meta/", "/meta/" } };
  const char *base = getenv("NV_FAKE_NET");
  for (size_t i = 0; base && base[0] && i < sizeof TO / sizeof TO[0]; i++) {
    size_t n = strlen(TO[i].real);
    if (strncmp(url, TO[i].real, n)) continue;
    snprintf(there, size, "%s%s%s", base, TO[i].fake, url + n);
    return there;
  }
  return url;
}
#endif

static char *net_download_inner2(const char *url, int seconds, long *size,
                                  const char *const *cab, int *status,
                                  char *etag, unsigned sizeEtag) {
  Bucket b = { NULL, 0 };
  HuntCab hunt;
  Watchdog watchdog;
  void *c, *list = NULL;
  int r = 0, attempt, reused = 0;
  unsigned long start, deadlineMs, spent = 0;
  hunt.dst = (etag && sizeEtag > 1) ? etag : NULL;
  hunt.size = sizeEtag;
  if (etag && sizeEtag) etag[0] = 0;
  if (status) *status = 0;
  if (!url || !*url || !open_()) return NULL;
#ifdef NV_MAC_VIDEO
  char there[2000];
  url = fakeNet(url, there, sizeof there);
#endif
  start = netNowMs();
  deadlineMs = (unsigned long)(seconds > 0 ? seconds : 30) * 1000UL;
  for (attempt = 0; ; attempt++) {
    unsigned long left2 = deadlineMs - spent;
    c = takeHandle(url);
    if (!c) return NULL;
    curl_setopt(c, OPT_URL, url);
    // ONLY WHEN SOMEONE ASKED. The handle is reused per thread (takeHandle) and
    // curl_easy_reset clears the options between requests, so leaving the
    // receiver installed here does not spill into the same thread's next
    // request — but there is also no reason to pay for a call per header on
    // every image download.
    if (hunt.dst || netTotalDst) {
      curl_setopt(c, OPT_HEADERFUNCTION, receiveCab);
      curl_setopt(c, OPT_HEADERDATA, &hunt);
    }
    curl_setopt(c, OPT_WRITEFUNCTION, receive);
    curl_setopt(c, OPT_WRITEDATA, &b);
    curl_setopt(c, OPT_FOLLOWLOCATION, (long)1);
    optionsCommon(c, left2);
    enableWatchdog(c, &watchdog, deadlineMs);
    curl_setopt(c, OPT_ACCEPT_ENCODING, "");   // "" = all the ones the lib supports
    if (cab && slist_append) {
      int k;
      for (k = 0; cab[k]; k++) list = slist_append(list, cab[k]);
      if (list) curl_setopt(c, OPT_HTTPHEADER, list);
    }
    r = perform(c, url, 1);
    viaHeard(c);
    { long fresh_ones = -1;
      if (curl_getinfo) curl_getinfo(c, INFO_NUM_CONNECTS, &fresh_ones);
      reused = fresh_ones == 0; }
    spent = netNowMs() - start;
    if (attempt == 0 && r != 0 && worthRepeat(r, &watchdog, b.n) && netViaSaid < 400 &&
        spent + 1000 < deadlineMs) {
      char sec[120];
      printf("[net] curl %d at %s (connection %s, %ld bytes, %lu ms): again on a new connection\n",
             r, net_url_public(url, sec, sizeof sec), reused ? "reusada" : "new",
             (long)b.n, spent);
      fflush(stdout);
      if (list) { curl_setopt(c, OPT_HTTPHEADER, (void *)0); if (slist_free) slist_free(list); list = NULL; }
      releaseHandleR(c, r, url);            // r != 0: descarta o handle
      free(b.p);
      b.p = NULL; b.n = 0;
      if (etag && sizeEtag) etag[0] = 0;
      continue;
    }
    break;
  }
  if (r == 42 && watchdog.stopped) r = 28;      // for the caller, and deadline
  netCurlLocal = r;
  if (netFinalDst && netFinalSize && curl_getinfo) {
    char *end_pos = NULL;
    curl_getinfo(c, INFO_URL_FINAL, &end_pos);
    snprintf(netFinalDst, netFinalSize, "%s", end_pos ? end_pos : "");
  }
  // HTTP STATUS, and not just libcurl's error code. MEASURED: in a home
  // navigation the log had 93 "decode falhou" and ZERO "[rede] falha" — that is,
  // curl_easy_perform returned 0 (TRANSPORT success) for responses that were not
  // the image. A 404, a 403 or a 429 is a successful transfer for libcurl; the
  // caller is the one who has to look at the status.
  //
  // Without this the error reached tex_cache nameless, which only saw "short
  // body" and returned 0 in silence — and the only symptom was a card without
  // art. The image signature that already exists there catches the 404 with a
  // LARGE error page; this check catches the rest, and says WHICH code it was.
  //
  // THE EXCEPTION is whoever asked for `status`: for Supabase, a 4xx is not a
  // failure, it is the response. The 404 body says WHICH function or table does
  // not exist (PGRST202 / PGRST205), and that string is what distinguishes "old
  // server" from "wrong parameter". Throwing the body away here would erase the
  // only clue.
  { long http = 0;
    if (curl_getinfo) curl_getinfo(c, INFO_RESPONSE_CODE, &http);
    if (status) *status = (int)http;
    if (http == 401 && notice401) notice401(url);
    if (!r && http >= 400 && !status) {
      if (list) { curl_setopt(c, OPT_HTTPHEADER, (void *)0); if (slist_free) slist_free(list); }
      releaseHandleR(c, r, url);
      free(b.p);
      { char sec[120];
        printf("[net] HTTP %ld at %s\n", http, net_url_public(url, sec, sizeof sec)); }
      fflush(stdout);
      return NULL;
    } }
  if (list) { curl_setopt(c, OPT_HTTPHEADER, (void *)0); if (slist_free) slist_free(list); }
  releaseHandleR(c, r, url);
  // 23 = CURLE_WRITE_ERROR. When there is a ceiling, it is the EXPECTED result:
  // the receiver deliberately returns fewer bytes to cut the connection as soon
  // as it fills. In that case what already came is exactly what was wanted —
  // treating it as a failure would throw away the whole header we just
  // downloaded.
  if (netCancelledLocal) {
    free(b.p);
    return NULL;
  }
  if (r == 23 && netLimitCurrent() > 0 && b.n > 0) r = 0;
  // CUT IN THE MIDDLE OF THE 206 (#92): Real-Debrid's CDN answers 206 to the
  // 256 KB Range and closes the connection after 77465 bytes, always. What came
  // is the true beginning of the requested chunk: it stays, with the code in
  // netCurlLocal, and whoever turned on netPartialOk (spanOneTurn) asks for
  // the rest. The handle was already discarded above (r != 0), along with the
  // dead connection.
  if ((r == 18 || r == 56) && netPartialOk && b.n > 0 && status && *status == 206) {
    char sec[120];
    printf("[net] cut %d at %s (connection %s, %ld bytes, %lu ms): keeping what came\n", r,
           net_url_public(url, sec, sizeof sec), reused ? "reusada" : "new",
           (long)b.n, spent);
    fflush(stdout);
    netBytesLocal = (long)b.n;
    if (size) *size = (long)b.n;
    return b.p;
  }
  // THE REST OF THE STORY in the log: which connection it went through, how much
  // came and how long it waited. "falha 28" alone does not separate a dead
  // connection (reused, 0 bytes), a slow network (bytes > 0, whole deadline) and
  // DNS/connection that did not open (new, 0 bytes). The start of the line stays
  // the same for whoever already searches for it.
  if (r != 0) { char sec[120]; free(b.p);
    printf("[net] failure %d at %s (connection %s, %ld bytes, %lu ms%s)\n", r,
           net_url_public(url, sec, sizeof sec), reused ? "reusada" : "new",
           (long)b.n, spent, attempt ? ", 2nd attempt" : "");
    fflush(stdout);
    return NULL; }
  netBytesLocal = (long)b.n;
  if (size) *size = (long)b.n;
  return b.p;
}

int net_url_final_cancel(const char *url, int seconds, char *dst, unsigned size,
                         volatile int *cancelled) {
  Bucket b = { NULL, 0 };
  void *c;
  char *end_pos = NULL;
  int r;
  Watchdog v;
  if (!url || !*url || !open_() || !curl_getinfo) return 0;
  c = takeHandle(url);
  if (!c) return 0;
  curl_setopt(c, OPT_URL, url);
  curl_setopt(c, OPT_WRITEFUNCTION, receive);
  curl_setopt(c, OPT_WRITEDATA, &b);
  curl_setopt(c, OPT_FOLLOWLOCATION, (long)1);
  optionsCommon(c, (unsigned long)(seconds > 0 ? seconds : 20) * 1000UL);
  // A tiny chunk instead of HEAD: several debrid servers answer HEAD with 405 or
  // lie about the redirect, but they honor Range.
  curl_setopt(c, OPT_RANGE, "0-64");
  // Only the cancellation: a server that takes its time still has the whole
  // deadline.
  if (cancelled) {
    enableWatchdog(c, &v, (unsigned long)(seconds > 0 ? seconds : 20) * 1000UL);
    v.stoppedMs = 0;
    netCancelLocal = cancelled;
  }
  r = perform(c, url, 1);
  if (cancelled) { netCancelLocal = NULL; netCancelledLocal = 0; }
  if (!r) curl_getinfo(c, INFO_URL_FINAL, &end_pos);
  if (!r && end_pos) snprintf(dst, size, "%s", end_pos);
  // SAY WHY IT FAILED. The caller (streams.c) only printed "N nao resolveu", and
  // "nao resolveu" covers very different things: a host that does not exist (6),
  // connection refused (7), timeout (28), TLS (35, 60) and HTTP 4xx/5xx from the
  // source's own server. Without separating them, every "it doesn't play" report
  // becomes guesswork — and that is exactly where this one got stuck.
  if (r || !end_pos) {
    long http = 0;
    char sec[120];
    curl_getinfo(c, INFO_RESPONSE_CODE, &http);
    printf("[net] final url failed: curl %d, HTTP %ld at %s\n", r, http,
           net_url_public(url, sec, sizeof sec));
    fflush(stdout);
  }
  releaseHandleR(c, r, url);
  free(b.p);
  return (!r && end_pos) ? 1 : 0;
}

int net_url_final(const char *url, int seconds, char *dst, unsigned size) {
  return net_url_final_cancel(url, seconds, dst, size, NULL);
}

char *net_post(const char *url, int seconds, const char *const *cab,
                  const char *body_text) {
  return net_post_st(url, seconds, cab, body_text, NULL);
}

// DELETE via CUSTOMREQUEST, and not via OPT_POST: Trakt only removes an item
// from the resume bar by DELETE /sync/playback/:id. See trakt_playback_remove.
char *net_erase(const char *url, int seconds, const char *const *cab,
                  int *status) {
  Bucket b = { NULL, 0 };
  void *c, *list = NULL;
  int r;
  if (status) *status = 0;
  if (!url || !*url || !open_()) return NULL;
  c = takeHandle(url);
  if (!c) return NULL;
  curl_setopt(c, OPT_URL, url);
  curl_setopt(c, OPT_WRITEFUNCTION, receive);
  curl_setopt(c, OPT_WRITEDATA, &b);
  optionsCommon(c, (unsigned long)(seconds > 0 ? seconds : 20) * 1000UL);
  curl_setopt(c, OPT_CUSTOMREQUEST, "DELETE");
  if (slist_append) {
    int k;
    for (k = 0; cab && cab[k]; k++) list = slist_append(list, cab[k]);
    if (list) curl_setopt(c, OPT_HTTPHEADER, list);
  }
  r = perform(c, url, 0);
  { long h = 0;
    if (!r && curl_getinfo) curl_getinfo(c, INFO_RESPONSE_CODE, &h);
    if (status) *status = (int)h;
    if (h == 401 && notice401) notice401(url); }
  if (list) { curl_setopt(c, OPT_HTTPHEADER, (void *)0); if (slist_free) slist_free(list); }
  releaseHandleR(c, r, url);
  if (r != 0) { free(b.p); return NULL; }
  // 204 without a body is the NORMAL response of an accepted DELETE: returning
  // NULL there would make the caller read success as a transport failure.
  if (!b.p) return strdup("");
  return b.p;
}

char *net_post_st(const char *url, int seconds, const char *const *cab,
                     const char *body_text, int *status) {
  Bucket b = { NULL, 0 };
  void *c, *list = NULL;
  int r;
  if (status) *status = 0;
  if (!url || !*url || !open_()) return NULL;
#ifdef NV_MAC_VIDEO
  char there[2000];
  if (!strncmp(url, "https://api.trakt.tv/scrobble/", 30) || !strncmp(url, "https://api.trakt.tv/sync/ratings", 33) ||
      !strncmp(url, "https://api.trakt.tv/users/hidden/dropped", 41)) url = fakeNet(url, there, sizeof there);
#endif
  c = takeHandle(url);
  if (!c) return NULL;
  curl_setopt(c, OPT_URL, url);
  curl_setopt(c, OPT_WRITEFUNCTION, receive);
  curl_setopt(c, OPT_WRITEDATA, &b);
  optionsCommon(c, (unsigned long)(seconds > 0 ? seconds : 20) * 1000UL);
  curl_setopt(c, OPT_POST, (long)1);
  curl_setopt(c, OPT_POSTFIELDS, body_text ? body_text : "");
  if (slist_append) {
    int k;
    // JSON is the default (Supabase, Trakt); whoever sends their own Content-Type
    // (Real-Debrid wants form-urlencoded) does not get a second one.
    { int hasCt = 0;
      for (k = 0; cab && cab[k]; k++) if (!strncasecmp(cab[k], "Content-Type:", 13)) hasCt = 1;
      if (!hasCt) list = slist_append(list, "Content-Type: application/json"); }
    for (k = 0; cab && cab[k]; k++) list = slist_append(list, cab[k]);
    if (list) curl_setopt(c, OPT_HTTPHEADER, list);
  }
  r = perform(c, url, 0);
  // The code comes out BEFORE the cleanup: after it the handle no longer exists.
  { long code = 0;
    if (!r && curl_getinfo) curl_getinfo(c, INFO_RESPONSE_CODE, &code);
    if (status) *status = (int)code;
    if (code == 401 && notice401) notice401(url); }
  if (list) { curl_setopt(c, OPT_HTTPHEADER, (void *)0); if (slist_free) slist_free(list); }
  releaseHandleR(c, r, url);
  // A TRANSPORT failure (r != 0) is still NULL — there was no response at all.
  // The body of a 4xx, on the contrary, is returned: that is where PostgREST
  // explains what was missing.
  if (r != 0) { free(b.p); return NULL; }
  return b.p ? b.p : strdup("");
}

// ------------------------------------------------------------ THROUGHPUT (curl)
//
// See net_measure_throughput in net.h. A receiver that COUNTS and discards, with a
// bucket of bytes per second since the first byte of the body. The cut (full
// window, byte ceiling, cancellation) is deliberate: the receiver returns 0 and
// libcurl aborts with 23 (or 42 by the watchdog), and the handle leaves the
// cache as on every cut (releaseHandleR with r != 0) — a connection aborted in
// the middle of a gigabytes-long body is never reused.
#define EMPTY_SEC_BUCKETS 64
typedef struct {
  unsigned long request, t0, windowMs, last;
  long long bytes, maxBytes;
  long long bucket[EMPTY_SEC_BUCKETS];
  int status, byWindow, byCeiling, did_cancel;
  volatile int *cancel;
} Counter;

// Status line of EACH response ("HTTP/1.1 302", then "HTTP/1.1 206"): the last
// one counts. The body of a 4xx/5xx is not a measurement of anything.
static size_t counterCab(void *data, size_t size, size_t count, void *u) {
  Counter *c = (Counter *)u;
  const char *s = (const char *)data;
  size_t b = size * count;
  if (b > 9 && !strncmp(s, "HTTP/", 5)) {
    const char *p = memchr(s, ' ', b);
    if (p) c->status = atoi(p + 1);
  }
  return b;
}

static size_t counterBody(void *data, size_t size, size_t count, void *u) {
  Counter *c = (Counter *)u;
  size_t b = size * count;
  unsigned long now = netNowMs(), el;
  (void)data;
  if (c->status >= 400) return 0;
  if (c->cancel && *c->cancel) { c->did_cancel = 1; return 0; }
  if (!c->t0) c->t0 = now;
  el = now - c->t0;
  if (el >= c->windowMs) { c->byWindow = 1; return 0; }
  if (el / 1000UL < EMPTY_SEC_BUCKETS) c->bucket[el / 1000UL] += (long long)b;
  c->bytes += (long long)b;
  c->last = now;
  if (c->maxBytes > 0 && c->bytes >= c->maxBytes) { c->byCeiling = 1; return 0; }
  return b;
}

// Called ~1x/s even without a byte: it is what closes the window of a STALLED
// body.
static int counterWatchdog(void *u, long long dt, long long dn, long long ut, long long un) {
  Counter *c = (Counter *)u;
  (void)dt; (void)dn; (void)ut; (void)un;
  if (c->cancel && *c->cancel) { c->did_cancel = 1; return 1; }
  if (c->t0 && netNowMs() - c->t0 >= c->windowMs) { c->byWindow = 1; return 1; }
  return 0;
}

int net_measure_throughput(const char *url, const char *const *cab, int seconds,
                     long start, long long maxBytes, volatile int *cancelled,
                     int *kbps, int nMax, NetThroughput *res,
                     char *final, unsigned sizeFinal) {
  static const Counter empty;
  Counter ct = empty;
  char track[40];
  void *c, *list = NULL;
  int r, k, nSec = 0;
  unsigned long el = 0;
  if (res) memset(res, 0, sizeof *res);
  if (final && sizeFinal) final[0] = 0;
  if (!url || !*url || !open_()) { if (res) res->error = 2; return 0; }
  if (seconds < 1) seconds = 1;
  ct.windowMs = (unsigned long)seconds * 1000UL;
  ct.maxBytes = maxBytes;
  ct.cancel = cancelled;
  ct.request = netNowMs();
  c = takeHandle(url);
  if (!c) { if (res) res->error = 2; return 0; }
  curl_setopt(c, OPT_URL, url);
  curl_setopt(c, OPT_WRITEFUNCTION, counterBody);
  curl_setopt(c, OPT_WRITEDATA, &ct);
  curl_setopt(c, OPT_HEADERFUNCTION, counterCab);
  curl_setopt(c, OPT_HEADERDATA, &ct);
  curl_setopt(c, OPT_FOLLOWLOCATION, (long)1);
  // Deadline: the window plus 8 s for DNS, TLS, redirects and the first byte. The
  // connectionMs of optionsCommon stays at the 5 s ceiling.
  optionsCommon(c, ct.windowMs + 8000UL);
  curl_setopt(c, OPT_XFERINFOFUNCTION, counterWatchdog);
  curl_setopt(c, OPT_XFERINFODATA, &ct);
  curl_setopt(c, OPT_NOPROGRESS, (long)0);
  // No ACCEPT_ENCODING: the throughput that matters is that of the file as the
  // player receives it, without any CDN gzip in between.
  if (start > 0) {
    snprintf(track, sizeof track, "%ld-", start);
    curl_setopt(c, OPT_RANGE, track);
  }
  if (cab && slist_append) {
    for (k = 0; cab[k]; k++) list = slist_append(list, cab[k]);
    if (list) curl_setopt(c, OPT_HTTPHEADER, list);
  }
  r = perform(c, url, 1);
  { long http = 0;
    if (curl_getinfo) curl_getinfo(c, INFO_RESPONSE_CODE, &http);
    if (http > 0) ct.status = (int)http; }
  if (final && sizeFinal && curl_getinfo) {
    char *end_pos = NULL;
    curl_getinfo(c, INFO_URL_FINAL, &end_pos);
    snprintf(final, sizeFinal, "%s", end_pos ? end_pos : "");
  }
  if (list) { curl_setopt(c, OPT_HTTPHEADER, (void *)0); if (slist_free) slist_free(list); }
  releaseHandleR(c, r, url);
  // A deliberate cut is not an error; neither is an exceeded deadline or a file
  // that ended with bytes in hand (the measurement is what came up to there).
  if (ct.byWindow || ct.byCeiling || ((r == 28 || r == 18) && ct.bytes > 0)) r = 0;
  if (ct.t0) el = ct.byWindow ? ct.windowMs : (ct.last ? ct.last : ct.t0) - ct.t0;
  if (kbps && nMax > 0 && ct.bytes > 0 && !ct.did_cancel && ct.status < 400 && r == 0) {
    nSec = (int)(el / 1000UL);
    if (nSec > nMax) nSec = nMax;
    if (nSec > EMPTY_SEC_BUCKETS) nSec = EMPTY_SEC_BUCKETS;
    for (k = 0; k < nSec; k++) kbps[k] = (int)(ct.bucket[k] * 8 / 1000);
    if (nSec == 0) {
      // Less than 1 s of body: a single sample, at the average rate of what came.
      kbps[0] = (int)(ct.bytes * 8 / (long long)(el > 0 ? el : 1));
      nSec = 1;
    }
  }
  if (res) {
    res->status = ct.status;
    res->error = ct.did_cancel ? 0 : r;
    res->bytes = ct.bytes;
    res->ms = el;
    res->waitMs = ct.t0 ? ct.t0 - ct.request : 0;
    res->cancelled = ct.did_cancel;
  }
  return nSec;
}

// See net_stream in net.h.
typedef struct {
  NetStream r;
  long long from;
  unsigned long stallMs, last;      // when something last came, or was last taken
  int (*take)(void *, const char *, size_t);
  int (*stop)(void *);
  void *u;
  int stopped, stalled, noRange;
  NetStream *out;                   // the caller's: told before the first bytes, so `take` knows the size
} Stream;

// The lines of every answer on the way (a 302, then the 206): the last ones count.
static size_t streamLine(void *data, size_t size, size_t count, void *u) {
  Stream *s = u;
  const char *l = data;
  const size_t n = size * count;
  if (n > 9 && !strncmp(l, "HTTP/", 5)) {
    const char *p = memchr(l, ' ', n);
    if (p) { s->r.status = atoi(p + 1); s->r.total = -1; s->r.type[0] = 0; }
  } else if (n > 13 && !strncasecmp(l, "content-type:", 13)) {
    size_t k = 13, e = n;
    while (k < n && l[k] == ' ') k++;
    while (e > k && (l[e - 1] == '\r' || l[e - 1] == '\n' || l[e - 1] == ' ')) e--;
    if (e - k < sizeof s->r.type) { memcpy(s->r.type, l + k, e - k); s->r.type[e - k] = 0; }
  } else if (n > 14 && !strncasecmp(l, "content-range:", 14)) {
    const char *bar = memchr(l, '/', n);
    if (bar && bar[1] >= '0' && bar[1] <= '9') s->r.total = strtoll(bar + 1, NULL, 10);
  } else if (n > 15 && s->r.status == 200 && !strncasecmp(l, "content-length:", 15))
    s->r.total = strtoll(l + 15, NULL, 10);
  return n;
}
static size_t streamBody(void *data, size_t size, size_t count, void *u) {
  Stream *s = u;
  const size_t n = size * count;
  if (s->r.status < 200 || s->r.status >= 300) return 0;
  if (s->from > 0 && s->r.status != 206) { s->noRange = 1; return 0; }
  if (s->out && !s->r.bytes) *s->out = s->r;
  if (!s->take(s->u, data, n)) { s->stopped = 1; return 0; }
  s->r.bytes += (long long)n;
  s->last = netNowMs();
  return n;
}
static int streamWatch(void *u, long long dt, long long dn, long long ut, long long un) {
  Stream *s = u;
  (void)dt; (void)dn; (void)ut; (void)un;
  if (s->stop && s->stop(s->u)) { s->stopped = 1; return 1; }
  if (netNowMs() - s->last > s->stallMs) { s->stalled = 1; return 1; }
  return 0;
}

int net_stream(const char *url, const char *const *cab, long long from, long long to,
               unsigned long stallMs, int (*take)(void *, const char *, size_t),
               int (*stop)(void *), void *u, NetStream *res, char *final, unsigned sizeFinal) {
  Stream s = { .r = { .total = -1 }, .from = from, .stallMs = stallMs, .last = netNowMs(),
               .take = take, .stop = stop, .u = u, .out = res };
  char range[64];
  void *c, *list = NULL;
  int r;
  if (res) *res = (NetStream){ .error = 2, .total = -1 };
  if (final && sizeFinal) final[0] = 0;
  if (!url || !*url || !open_() || !(c = takeHandle(url))) return 0;
  optionsCommon(c, 10000);
  curl_setopt(c, OPT_TIMEOUT_MS, (long)0);          // a film takes as long as it takes
  curl_setopt(c, OPT_URL, url);
  curl_setopt(c, OPT_WRITEFUNCTION, streamBody);
  curl_setopt(c, OPT_WRITEDATA, &s);
  curl_setopt(c, OPT_HEADERFUNCTION, streamLine);
  curl_setopt(c, OPT_HEADERDATA, &s);
  curl_setopt(c, OPT_FOLLOWLOCATION, (long)1);
  curl_setopt(c, OPT_BUFFERSIZE, (long)262144);     // 100 Mbit/s in pieces of 16 KB is a lot of pieces
  curl_setopt(c, OPT_XFERINFOFUNCTION, streamWatch);
  curl_setopt(c, OPT_XFERINFODATA, &s);
  curl_setopt(c, OPT_NOPROGRESS, (long)0);
  if (to > 0) snprintf(range, sizeof range, "%lld-%lld", from, to - 1);
  else        snprintf(range, sizeof range, "%lld-", from);
  curl_setopt(c, OPT_RANGE, range);
  if (cab && slist_append) {
    for (int k = 0; cab[k]; k++) list = slist_append(list, cab[k]);
    if (list) curl_setopt(c, OPT_HTTPHEADER, list);
  }
  r = perform(c, url, 1);
  viaHeard(c);
  { long http = 0;
    if (curl_getinfo) curl_getinfo(c, INFO_RESPONSE_CODE, &http);
    if (http > 0) s.r.status = (int)http; }
  if (final && sizeFinal && curl_getinfo) {
    char *end_pos = NULL;
    curl_getinfo(c, INFO_URL_FINAL, &end_pos);
    snprintf(final, sizeFinal, "%s", end_pos ? end_pos : "");
  }
  if (list) { curl_setopt(c, OPT_HTTPHEADER, (void *)0); if (slist_free) slist_free(list); }
  releaseHandleR(c, r, url);
  s.r.error = s.stopped ? 0 : r;
  if (res) *res = s.r;
  if (r && !s.stopped) {
    char sec[120];
    printf("[net] stream of %s ended early: curl %d, HTTP %d, %lld bytes%s%s\n",
           net_url_public(url, sec, sizeof sec), r, s.r.status, s.r.bytes,
           s.stalled ? ", nothing came any more" : "", s.noRange ? ", it knows no byte ranges" : "");
    fflush(stdout);
  }
  return r == 0 && s.r.status >= 200 && s.r.status < 300;
}

typedef struct { NetAnswer *a; size_t nHead, max; } Asked;
static size_t askedLine(void *data, size_t size, size_t count, void *u) {
  Asked *s = u;
  const size_t n = size * count;
  char *p;
  if (n > 5 && !strncmp(data, "HTTP/", 5)) { s->nHead = 0; return n; }      // of the last answer only
  if (n < 3 || s->nHead + n > 65536 || !(p = realloc(s->a->headers, s->nHead + n + 1))) return n;
  s->a->headers = p;
  for (size_t i = 0; i < n; i++) if (((char *)data)[i] != '\r') p[s->nHead++] = ((char *)data)[i];
  p[s->nHead] = 0;
  return n;
}
static size_t askedBody(void *data, size_t size, size_t count, void *u) {
  Asked *s = u;
  size_t n = size * count, take = s->a->n + n > s->max ? s->max - s->a->n : n;
  char *p = realloc(s->a->body, s->a->n + take + 1);
  if (!p) return 0;
  memcpy(p + s->a->n, data, take);
  s->a->body = p; s->a->n += take; p[s->a->n] = 0;
  if (take < n) { s->a->cut = 1; return 0; }
  return n;
}
int net_ask(const char *method, const char *url, int seconds, const char *const *headers, const char *body, size_t nBody, size_t max, NetAnswer *a) {
  Asked s = { a, 0, max };
  void *c, *list = NULL;
  char *end = NULL;
  long http = 0;
  const int get = !strcmp(method, "GET");
  memset(a, 0, sizeof *a);
  a->error = 2;
  if ((strncmp(url, "https://", 8) && strncmp(url, "http://", 7)) || !open_() || !(c = takeHandle(url))) return 0;
  curl_setopt(c, OPT_URL, url);
  curl_setopt(c, OPT_WRITEFUNCTION, askedBody); curl_setopt(c, OPT_WRITEDATA, &s);
  curl_setopt(c, OPT_HEADERFUNCTION, askedLine); curl_setopt(c, OPT_HEADERDATA, &s);
  curl_setopt(c, OPT_FOLLOWLOCATION, (long)1);
  optionsCommon(c, (unsigned long)(seconds > 0 ? seconds : 15) * 1000UL);
  curl_setopt(c, OPT_ACCEPT_ENCODING, "");
  if (!strcmp(method, "POST") || !strcmp(method, "PUT")) {
    curl_setopt(c, OPT_POST, (long)1);
    curl_setopt(c, OPT_POSTFIELDS, body ? body : "");
    curl_setopt(c, OPT_POSTFIELDSIZE, (long)nBody);
  }
  if (!get && strcmp(method, "POST")) curl_setopt(c, OPT_CUSTOMREQUEST, method);
  if (slist_append) {
    for (int k = 0; headers && headers[k]; k++) list = slist_append(list, headers[k]);
    if (list) curl_setopt(c, OPT_HTTPHEADER, list);
  }
  a->error = perform(c, url, get);
  if (curl_getinfo) { curl_getinfo(c, INFO_RESPONSE_CODE, &http); curl_getinfo(c, INFO_URL_FINAL, &end); }
  a->status = (int)http;
  snprintf(a->final, sizeof a->final, "%s", end ? end : url);
  if (list) { curl_setopt(c, OPT_HTTPHEADER, (void *)0); if (slist_free) slist_free(list); }
  releaseHandleR(c, a->error, url);
  if (a->cut) a->error = 0;
  return !a->error && a->status > 0;
}

#endif  /* __EMSCRIPTEN__ */

static unsigned long netNowMs(void) {
  struct timespec ts;
  if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) return 0;
  return (unsigned long)ts.tv_sec * 1000UL + (unsigned long)ts.tv_nsec / 1000000UL;
}

// ------------------------------------------------------------ RANGE IN CHUNKS
//
// #92, 1.4.6 (Real-Debrid through Torrentio, LG): the CDN answers 206 to
// mkvass's 256 KB Range and closes the connection after 77465 bytes, EVERY time
// (curl 18, ~200 ms). The module threw the body away and asked for the SAME
// Range again — forever, and the subtitle never came. It is not known whether
// the cut is a per-request ceiling or the CDN dropping extra connections on the
// same link (mkvass opened three extras with the video playing); both sides are
// handled:
//   - what came STAYS, and the loop asks only for the rest, from byte
//     ini+received;
//   - the host gets a request CEILING (what came rounded down to 16 KB, at
//     least NET_CUT_MIN), remembered for the whole session: the following
//     requests already go out in chunks that fit, without a cut and with the
//     connection reused;
//   - net_cut_host tells mkvass, which moves to ONE extra connection.
#define NET_CUT_MIN    (32L * 1024)
#define NET_CUT_HOSTS  8
// CUTS of a stretch before giving up. It counts only the chunk the server
// closed midway, not the one that already came out the size of the ceiling on
// purpose: a 5.6 MB fonts attachment (#92, fansub from the 25/09 report) is 176
// chunks of 32 KB, and the old limit of 32 CHUNKS made the stretch always fail,
// with no cut at all.
#define NET_CHUNKS_MAX  32

// REST REFUSED (#92, v1.4.7, webOS 25 + Real-Debrid): after a cut, the request
// for the rest comes back with ZERO bytes in ~140 ms, every time, and the 2 s
// and 5 s attempts only repeat the refusal. Whoever calls reads this right
// after net_download_span_st, ON THE SAME THREAD, to really back off.
static _Thread_local int netRestRefused;
int net_rest_refused(void) { return netRestRefused; }

typedef struct { char h[96]; long ceiling; } CutHost;
static CutHost cutHost[NET_CUT_HOSTS];
static int cutNext;
static pthread_mutex_t cutLock = PTHREAD_MUTEX_INITIALIZER;

// "https://a.b:443" from "https://a.b:443/x?y": the scheme and the port count.
static void cutHostOf(const char *u, char *h, size_t n) {
  const char *p = u ? strstr(u, "://") : NULL;
  size_t k;
  h[0] = 0;
  if (!p || n == 0) return;
  k = (size_t)(p + 3 - u) + strcspn(p + 3, "/?#");
  if (k >= n) k = n - 1;
  memcpy(h, u, k);
  h[k] = 0;
}

long net_cut_host(const char *url) {
  char h[96];
  long t = 0;
  int i;
  cutHostOf(url, h, sizeof h);
  if (!h[0]) return 0;
  pthread_mutex_lock(&cutLock);
  for (i = 0; i < NET_CUT_HOSTS; i++)
    if (cutHost[i].ceiling && !strcmp(cutHost[i].h, h)) { t = cutHost[i].ceiling; break; }
  pthread_mutex_unlock(&cutLock);
  return t;
}

// The host of `url` cut a 206 after `veio` bytes. It only LOWERS the ceiling.
static void cutLearn(const char *url, long came) {
  char h[96], sec[120];
  long ceiling = (came / (16L * 1024)) * (16L * 1024);
  int i, found = -1, changed = 0;
  if (ceiling < NET_CUT_MIN) ceiling = NET_CUT_MIN;
  cutHostOf(url, h, sizeof h);
  if (!h[0]) return;
  pthread_mutex_lock(&cutLock);
  for (i = 0; i < NET_CUT_HOSTS; i++)
    if (cutHost[i].ceiling && !strcmp(cutHost[i].h, h)) { found = i; break; }
  if (found < 0) {
    found = cutNext; cutNext = (cutNext + 1) % NET_CUT_HOSTS;
    snprintf(cutHost[found].h, sizeof cutHost[found].h, "%s", h);
    cutHost[found].ceiling = ceiling; changed = 1;
  } else if (ceiling < cutHost[found].ceiling) { cutHost[found].ceiling = ceiling; changed = 1; }
  pthread_mutex_unlock(&cutLock);
  if (changed) {
    printf("[net] %s cuts Range at %ld bytes: requests of up to %ld KB on this host from now on\n",
           net_url_public(url, sec, sizeof sec), came, ceiling / 1024);
    fflush(stdout);
  }
}

char *net_download_span_st(const char *url, int seconds, long ini, long end_pos,
                            long *size, int *status, int *error,
                            char *final, unsigned sizeFinal) {
  unsigned long t0 = netNowMs(),
                deadline = (unsigned long)(seconds > 0 ? seconds : 30) * 1000UL;
  long request = end_pos - ini + 1, came = 0;
  char *buf = NULL;
  int st = 0, e = 0, chunks = 0, cuts = 0;
  // `atual`: the address of the following chunks (the final one, after the first:
  // without paying for the redirect again). `fin`: the final of each response.
  char current[4096], fin[4096];
  if (size) *size = 0;
  if (status) *status = 0;
  if (error) *error = 0;
  if (final && sizeFinal) final[0] = 0;
  netRestRefused = 0;
  if (!url || request <= 0) return spanOneTurn(url, seconds, ini, end_pos, size, status, error, final, sizeFinal);
  snprintf(current, sizeof current, "%s", url);
  for (;;) {
    long a = ini + came, b = end_pos, n = 0, ceiling = net_cut_host(current);
    int sec = seconds, cut;
    char *r;
    if (ceiling <= 0) ceiling = net_cut_host(url);
    if (ceiling > 0 && b - a + 1 > ceiling) b = a + ceiling - 1;
    if (chunks > 0) {
      unsigned long spent = netNowMs() - t0;
      if (spent + 1000UL > deadline) { e = e ? e : 28; goto failed; }
      sec = (int)((deadline - spent + 999UL) / 1000UL);
    }
    r = spanOneTurn(current, sec, a, b, &n, &st, &e, fin, sizeof fin);
    chunks++;
    if (chunks == 1 && final && sizeFinal) snprintf(final, sizeFinal, "%s", fin);
    // Following chunk that failed without bringing ANYTHING, quickly (not the
    // deadline): the server refused the rest. The difference from "slow network"
    // is what decides the long backoff in mkvass.
    if (!r && came > 0 && n == 0 && e != 28) netRestRefused = 1;
    if (!r) goto failed;
    // Without a 206 the server ignored the Range (200 with the start of the file):
    // on the first request that is the usual contract (the caller gets what
    // came); in the middle of a stretch already in chunks, what would come is
    // not the rest.
    if (st != 206) {
      if (chunks == 1) { if (size) *size = n; if (status) *status = st; return r; }
      free(r); goto failed;
    }
    cut = e != 0;
    { char *nv = realloc(buf, (size_t)(came + n + 1));
      if (!nv) { free(r); goto failed; }
      buf = nv; memcpy(buf + came, r, (size_t)n); came += n; buf[came] = 0; free(r); }
    if (cut) {
      cuts++;
      cutLearn(current, n);
      if (strcmp(current, url)) cutLearn(url, n);
      printf("[net] Range %ld+%ld: %ld of %ld bytes so far, asking for the rest (chunk %d)\n",
             ini, request, came, request, chunks);
      fflush(stdout);
    }
    if (fin[0]) snprintf(current, sizeof current, "%s", fin);
    if (came >= request) break;
    // Complete response and shorter than the request: the file ended.
    if (!cut && n < b - a + 1) break;
    if (cuts >= NET_CHUNKS_MAX) goto failed;
  }
  if (size) *size = came;
  if (status) *status = 206;
  return buf;
failed:
  // No progress: what already came is lost (the caller asks for the stretch
  // again, and the learned ceiling makes the next request fit).
  if (came > 0) {
    printf("[net] Range %ld+%ld without progress after %ld bytes in %d chunk(s) (HTTP %d, curl %d%s)\n",
           ini, request, came, chunks, st, e,
           netRestRefused ? ", the server refused the rest" : "");
    fflush(stdout);
  }
  free(buf);
  if (size) *size = 0;
  if (status) *status = st;
  if (error) *error = e ? e : (came > 0 ? 18 : 0);
  return NULL;
}

char *net_download_span(const char *url, int seconds, long ini, long end_pos,
                         long *size) {
  return net_download_span_st(url, seconds, ini, end_pos, size, NULL, NULL, NULL, 0);
}

char *net_download_measured(const char *url, int seconds,
                         const char *const *headers, NetMeasure *measure) {
  return net_download_measured_control(url, seconds, headers, NULL, measure);
}

char *net_download_measured_control(const char *url, int seconds,
                                  const char *const *headers,
                                  const NetControl *control,
                                  NetMeasure *measure) {
  int status = 0;
  unsigned long start = netNowMs();
  char *body_text;
  long limit = control ? control->max_bytes : 0;
  volatile int *cancel = control ? control->cancelled : NULL;
  netLimitLocal = limit > 0 ? limit : 0;
  netCancelLocal = cancel;
  netLimitedLocal = 0;
  netCancelledLocal = 0;
  netBytesLocal = 0;
  body_text = net_download_st(url, seconds, headers, &status);
  if (measure) {
    measure->status = status;
    measure->bytes = netBytesLocal;
    measure->ms = netNowMs() - start;
    measure->limited = netLimitedLocal;
    measure->cancelled = netCancelledLocal;
  }
  netLimitLocal = 0;
  netCancelLocal = NULL;
  netLimitedLocal = 0;
  netCancelledLocal = 0;
  netBytesLocal = 0;
  return body_text;
}

char *net_download_bin_measured_control(const char *url, int seconds,
                                      const char *const *headers,
                                      const NetControl *control,
                                      long *size, NetMeasure *measure) {
  int status = 0;
  unsigned long start = netNowMs();
  char *body_text;
  long limit = control ? control->max_bytes : 0;
  volatile int *cancel = control ? control->cancelled : NULL;
  netLimitLocal = limit > 0 ? limit : 0;
  netCancelLocal = cancel;
  netLimitedLocal = 0;
  netCancelledLocal = 0;
  netBytesLocal = 0;
  body_text = net_download_st(url, seconds, headers, &status);
  if (size) *size = netBytesLocal;
  if (measure) {
    measure->status = status;
    measure->bytes = netBytesLocal;
    measure->ms = netNowMs() - start;
    measure->limited = netLimitedLocal;
    measure->cancelled = netCancelledLocal;
  }
  netLimitLocal = 0;
  netCancelLocal = NULL;
  netLimitedLocal = 0;
  netCancelledLocal = 0;
  netBytesLocal = 0;
  return body_text;
}
