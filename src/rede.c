#include "rede.h"
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <dlfcn.h>
#include <time.h>

/* Local control of the current request. The state is never shared
 * between pollings: each thread gets its own ceiling and its cancel token. */
static _Thread_local long redeLimiteLocal;
static _Thread_local volatile int *redeCancelLocal;
static _Thread_local int redeLimitouLocal;
static _Thread_local int redeCancelouLocal;
static _Thread_local long redeBytesLocal;
static unsigned long redeAgoraMs(void);

static long redeLimiteAtual(void) {
  if (redeLimiteLocal > 0) return redeLimiteLocal;
  return rede_teto > 0 ? rede_teto : 0;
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
// WHY SYNCHRONOUS XHR AND NOT emscripten_fetch: rede_url_final needs the FINAL
// ADDRESS after the redirects, to tell a debrid link that leads to the file
// from one that leads to "downloading.mp4". emscripten_fetch does not expose
// that; XHR does, in responseURL. One mechanism, with headers, status, Range
// and final address, is simpler than two.
//
// Synchronous XHR BLOCKS the calling thread, which is exactly the contract of
// rede_baixar ("BLOQUEIA — chamar de um fio proprio"). On worker threads it is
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
EM_JS(char *, nv_http, (const char *metodo, const char *url, const char *cabs,
                        const char *corpo, int *tam, int *status,
                        char *urlFinal, int urlFinalTam,
                        char *etag, int etagTam), {
  var m = UTF8ToString(metodo), u = UTF8ToString(url);
  var xhr = new XMLHttpRequest();
  try {
    xhr.open(m, u, false);   // false = sincrono
  } catch (e) { return 0; }
  // Reads the response as RAW text, byte by byte. responseType='arraybuffer' is
  // forbidden in synchronous XHR on the main thread, and the same function
  // serves both sides; this charset trick delivers the bytes intact in either.
  try { xhr.overrideMimeType("text/plain; charset=x-user-defined"); } catch (e) {}
  if (cabs) {
    UTF8ToString(cabs).split("\n").forEach(function (linha) {
      var i = linha.indexOf(":");
      if (i <= 0) return;
      try {
        xhr.setRequestHeader(linha.slice(0, i).trim(), linha.slice(i + 1).trim());
      } catch (e) {}
    });
  }
  try {
    xhr.send(corpo ? UTF8ToString(corpo) : null);
  } catch (e) { return 0; }

  if (status) HEAP32[status >> 2] = xhr.status;
  if (urlFinal && urlFinalTam > 0) {
    stringToUTF8(xhr.responseURL || "", urlFinal, urlFinalTam);
  }
  // RESPONSE header, for rede_baixar_etag. getResponseHeader returns null when
  // the server did not send the header (or when CORS hides it); in both cases
  // the empty string is the right answer for the caller.
  if (etag && etagTam > 0) {
    stringToUTF8(xhr.getResponseHeader("etag") || "", etag, etagTam);
  }

  var s = xhr.responseText || "";
  var n = s.length;
  var p = _malloc(n + 1);
  if (!p) return 0;
  for (var i = 0; i < n; i++) HEAPU8[p + i] = s.charCodeAt(i) & 0xff;
  HEAPU8[p + n] = 0;
  if (tam) HEAP32[tam >> 2] = n;
  return p;
});

_Thread_local long rede_teto = 0;
// Destination of the final address of the next request (only
// rede_baixar_trecho_st turns it on).
static _Thread_local char *redeFinalDst;
static _Thread_local unsigned redeFinalTam;

void rede_preparar(void) { }   // there is no library to load

// Joins the header vector into a string with one line per header.
static char *juntarCabs(const char *const *cab, const char *extra) {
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

// Single listener for 401s — see rede_avisar_401 in the header.
static void (*aviso401)(const char *url);
void rede_avisar_401(void (*f)(const char *url)) { aviso401 = f; }

static char *pedir2(const char *metodo, const char *url, const char *const *cab,
                    const char *extraCab, const char *corpo,
                    long *tam, int *status, char *etag, unsigned tamEtag) {
  char *cabs, *corpoResp;
  int n = 0, http = 0;
  if (etag && tamEtag) etag[0] = 0;
  if (status) *status = 0;
  if (!url || !*url) return NULL;
  cabs = juntarCabs(cab, extraCab);
  corpoResp = nv_http(metodo, url, cabs, corpo, &n, &http,
                      redeFinalDst, (int)redeFinalTam, etag, (int)tamEtag);
  free(cabs);
  if (status) *status = http;
  if (http == 401 && aviso401) aviso401(url);
  if (!corpoResp) { char seg[120];
    printf("[rede] falhou em %s\n", rede_url_publica(url, seg, sizeof seg));
    return NULL; }

  if (redeCancelLocal && *redeCancelLocal) {
    redeCancelouLocal = 1;
    free(corpoResp);
    return NULL;
  }

  // CEILING: here it only CUTS, it does not interrupt.
  //
  // In libcurl the ceiling aborted the connection from inside the receiver, so a
  // server that ignores the Range stopped sending. Synchronous XHR has no such
  // cut point: when the call returns, the WHOLE body has already arrived. A
  // server that ignores the Range on a 20 GB file would download the 20 GB
  // before this line ran. It is recorded as a real limitation of this target,
  // not as a detail: if rede_baixar_trecho starts hanging the app, this is it.
  if (rede_teto > 0 && (long)n > rede_teto) {
    n = (int)rede_teto;
    corpoResp[n] = 0;
  }
  if (redeLimiteAtual() > 0 && (long)n > redeLimiteAtual()) {
    n = (int)redeLimiteAtual();
    corpoResp[n] = 0;
    redeLimitouLocal = 1;
  }
  redeBytesLocal = n;

  // Same rule as the libcurl path: 4xx becomes NULL for whoever did NOT ask for
  // status, and the body is returned for whoever did — the PostgREST error body
  // is the only clue about which function or table was missing.
  if (http >= 400 && !status) {
    free(corpoResp);
    { char seg[120];
      printf("[rede] HTTP %d em %s\n", http, rede_url_publica(url, seg, sizeof seg)); }
    fflush(stdout);
    return NULL;
  }
  if (tam) *tam = n;
  return corpoResp;
}

static char *pedir(const char *metodo, const char *url, const char *const *cab,
                   const char *extraCab, const char *corpo,
                   long *tam, int *status) {
  return pedir2(metodo, url, cab, extraCab, corpo, tam, status, NULL, 0);
}

char *rede_baixar_etag(const char *url, int segundos, const char *const *cab,
                       int *status, char *etag, unsigned tamEtag) {
  (void)segundos;
  return pedir2("GET", url, cab, NULL, NULL, NULL, status, etag, tamEtag);
}

char *rede_baixar_faixa_total(const char *url, int segundos, const char *const *cab,
                              const char *faixa, long *tam, long long *total) {
  (void)url; (void)segundos; (void)cab; (void)faixa;
  if (tam) *tam = 0;
  if (total) *total = -1;
  return NULL;   // XHR does not expose Content-Range here; the hash is skipped
}

char *rede_baixar(const char *url, int segundos) {
  (void)segundos;
  return pedir("GET", url, NULL, NULL, NULL, NULL, NULL);
}

char *rede_baixar_bin(const char *url, int segundos, long *tam) {
  (void)segundos;
  return pedir("GET", url, NULL, NULL, NULL, tam, NULL);
}

char *rede_baixar_com(const char *url, int segundos, const char *const *cab) {
  (void)segundos;
  return pedir("GET", url, cab, NULL, NULL, NULL, NULL);
}

// See rede.h. Without `status` for pedir2, which then already returns NULL on
// >= 400 and logs only the host (rede_url_publica) — the panel url goes in the
// body and never passes through here in a log.
char *rede_postar_bin(const char *url, int segundos, const char *corpo, long *tam) {
  (void)segundos;
  return pedir("POST", url, NULL, "Content-Type: text/plain", corpo ? corpo : "", tam, NULL);
}

char *rede_baixar_st(const char *url, int segundos, const char *const *cab,
                     int *status) {
  (void)segundos;
  return pedir("GET", url, cab, NULL, NULL, NULL, status);
}

// ONE Range request (the chunked loop is rede_baixar_trecho_st, at the end of
// the file). XHR does not deliver a cut body: a connection that closes before
// Content-Length is a network error and the body is gone — here there is never
// a "partial".
static char *trechoUmaVez(const char *url, int segundos, long ini, long fim,
                          long *tam, int *status, int *erro,
                          char *final, unsigned tamFinal) {
  char faixa[80];
  const char *cab[2];
  char *r;
  int st = 0;
  (void)segundos;
  if (erro) *erro = 0;
  if (final && tamFinal) final[0] = 0;
  snprintf(faixa, sizeof faixa, "Range: bytes=%ld-%ld", ini, fim);
  cab[0] = faixa; cab[1] = NULL;
  rede_teto = fim - ini + 1;
  redeFinalDst = final; redeFinalTam = final ? tamFinal : 0;
  r = pedir("GET", url, cab, NULL, NULL, tam, &st);
  redeFinalDst = NULL; redeFinalTam = 0;
  rede_teto = 0;
  if (status) *status = st;
  // With `status` pedir returns the error body; here the body is only valid on
// 2xx.
  if (r && (st < 200 || st >= 300)) {
    char seg[120];
    printf("[rede] HTTP %d em %s\n", st, rede_url_publica(url, seg, sizeof seg));
    fflush(stdout);
    free(r); r = NULL;
    if (tam) *tam = 0;
  }
  return r;
}

char *rede_postar(const char *url, int segundos, const char *const *cab,
                  const char *corpo) {
  return rede_postar_st(url, segundos, cab, corpo, NULL);
}

// DELETING is a real verb here, and not a POST with an empty body: Trakt
// removes an item from the resume bar by DELETE /sync/playback/:id, and answers
// 404 to a POST on the same URL. See trakt_playback_remover.
char *rede_apagar(const char *url, int segundos, const char *const *cab,
                  int *status) {
  char *r;
  (void)segundos;
  r = pedir("DELETE", url, cab, NULL, NULL, NULL, status);
  // 204 without a body is the NORMAL response of an accepted DELETE. Returning
  // NULL there would make the caller read success as a transport failure.
  if (!r && status && *status > 0) return strdup("");
  return r;
}

char *rede_postar_st(const char *url, int segundos, const char *const *cab,
                     const char *corpo, int *status) {
  int temCt = 0, k;
  char *r;
  (void)segundos;
  // JSON is the default (Supabase, Trakt); whoever sends their own Content-Type
  // (Real-Debrid wants form-urlencoded) does not get a second one.
  for (k = 0; cab && cab[k]; k++)
    if (!strncasecmp(cab[k], "Content-Type:", 13)) temCt = 1;
  r = pedir("POST", url, cab, temCt ? NULL : "Content-Type: application/json",
            corpo ? corpo : "", NULL, status);
  // A TRANSPORT failure is still NULL; a 4xx body is returned. A POST that
  // answered with an empty body returns "" and not NULL, as in the other path.
  if (!r && status && *status > 0) return strdup("");
  return r;
}

int rede_url_final(const char *url, int segundos, char *dst, unsigned tam) {
  const char *cab[2];
  char *corpo;
  int n = 0, http = 0;
  char *cabs;
  (void)segundos;
  if (!url || !*url || !dst || tam == 0) return 0;
  dst[0] = 0;
  // A tiny chunk instead of HEAD, for the same reason as the other path: debrid
  // servers answer HEAD with 405 or lie about the redirect, but they honor
  // Range.
  cab[0] = "Range: bytes=0-64"; cab[1] = NULL;
  cabs = juntarCabs(cab, NULL);
  corpo = nv_http("GET", url, cabs, NULL, &n, &http, dst, (int)tam, NULL, 0);
  free(cabs);
  free(corpo);
  return dst[0] ? 1 : 0;
}

// THROUGHPUT ON TIZEN (see rede_medir_vazao in rede.h). Synchronous XHR only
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
EM_JS(int, nv_http_contar, (const char *url, const char *cabs, double ini,
                            double fim, int *status, char *urlFinal,
                            int urlFinalTam), {
  var xhr = new XMLHttpRequest();
  HEAP32[status >> 2] = 0;
  try { xhr.open("GET", UTF8ToString(url), false); } catch (e) { return -1; }
  try { xhr.overrideMimeType("text/plain; charset=x-user-defined"); } catch (e) {}
  if (cabs) {
    UTF8ToString(cabs).split("\n").forEach(function (linha) {
      var i = linha.indexOf(":");
      if (i <= 0) return;
      try {
        xhr.setRequestHeader(linha.slice(0, i).trim(), linha.slice(i + 1).trim());
      } catch (e) {}
    });
  }
  try { xhr.setRequestHeader("Range", "bytes=" + ini + "-" + fim); } catch (e) {}
  try { xhr.send(null); } catch (e) { return -1; }
  HEAP32[status >> 2] = xhr.status;
  if (urlFinal && urlFinalTam > 0) stringToUTF8(xhr.responseURL || "", urlFinal, urlFinalTam);
  var s = xhr.responseText || "";
  return s.length;
});

int rede_medir_vazao(const char *url, const char *const *cab, int segundos,
                     long inicio, long long maxBytes, volatile int *cancelado,
                     int *kbps, int nMax, RedeVazao *res,
                     char *final, unsigned tamFinal) {
  char *cabs;
  char atual[4096];
  unsigned long t0, janela, gasto = 0;
  long long pos = inicio > 0 ? inicio : 0, total = 0, pedaco = 1024LL * 1024LL;
  int nSeg = 0, primeiro = 1;
  if (res) memset(res, 0, sizeof *res);
  if (final && tamFinal) final[0] = 0;
  if (!url || !*url) { if (res) res->erro = 2; return 0; }
  if (segundos < 1) segundos = 1;
  janela = (unsigned long)segundos * 1000UL;
  snprintf(atual, sizeof atual, "%s", url);
  cabs = juntarCabs(cab, NULL);
  t0 = redeAgoraMs();
  while (gasto < janela && (maxBytes <= 0 || total < maxBytes)) {
    unsigned long a = redeAgoraMs(), dt;
    int st = 0, n, k, reps;
    char fin[4096];
    if (cancelado && *cancelado) { if (res) res->cancelado = 1; break; }
    fin[0] = 0;
    n = nv_http_contar(atual, cabs, (double)pos, (double)(pos + pedaco - 1), &st,
                       fin, (int)sizeof fin);
    dt = redeAgoraMs() - a;
    if (res) res->status = st;
    if (primeiro && final && tamFinal) snprintf(final, tamFinal, "%s", fin);
    if (n < 0 || st == 0) { if (res) res->erro = -1; break; }
    if (st < 200 || st >= 300 || n == 0) break;
    if (primeiro && res) res->esperaMs = dt;
    primeiro = 0;
    // The following chunks go straight to the final address: without paying for
    // the addon's redirect again on every chunk.
    if (fin[0]) snprintf(atual, sizeof atual, "%s", fin);
    total += n;
    pos += n;
    gasto = redeAgoraMs() - t0;
    reps = (int)(dt / 1000UL);
    if (reps < 1) reps = 1;
    for (k = 0; k < reps && kbps && nSeg < nMax; k++)
      kbps[nSeg++] = (int)((long long)n * 8 / (long long)(dt > 0 ? dt : 1));
    if (st == 200) break;              // Range ignorado: veio o arquivo todo
    if ((long long)n < pedaco) break;  // o arquivo acabou
    if (dt < 700UL && pedaco < 8LL * 1024LL * 1024LL) pedaco *= 2;
  }
  free(cabs);
  if (res) {
    res->bytes = total;
    res->ms = gasto;
    if (cancelado && *cancelado) res->cancelado = 1;
  }
  if (res && res->cancelado) return 0;
  return nSeg;
}

#else

// libcurl code of the last request of THIS thread (0 = transport ok). Only
// rede_baixar_trecho_st reads it: the rest of the module keeps returning NULL
// and logging.
static _Thread_local int redeCurlLocal;
// Destination of the final address of the next request (only
// rede_baixar_trecho_st turns it on).
static _Thread_local char *redeFinalDst;
static _Thread_local unsigned redeFinalTam;
// 1 = the current request accepts a CUT body (a 206 that closed before the
// end): only trechoUmaVez turns it on. See the note there.
static _Thread_local int redeParcialOk;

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
#define INFO_URL_FINAL    1048577
#define OPT_POSTFIELDS      10015
#define OPT_POST               47
// CURLOPT_CUSTOMREQUEST. Numeric like the others: this layer opens libcurl by
// dlopen and never includes curl.h, so the constants are transcribed.
#define OPT_CUSTOMREQUEST   10036
// CURLINFO_RESPONSE_CODE = CURLINFO_LONG (0x200000) + 2.
#define INFO_RESPONSE_CODE   2097154
// RESPONSE headers. Only rede_baixar_etag asks for them; see the note there.
#define OPT_HEADERFUNCTION  20079
#define OPT_HEADERDATA      10029
// CURLOPT_MAXCONNECTS: size of the handle's connection cache. See pegarHandle.
#define OPT_MAXCONNECTS        71
// Deadlines in milliseconds (7.16.2+), so the second attempt fits in what is
// left of the request's deadline. See rede_baixar_interno2.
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

// Single listener for 401s — see rede_avisar_401 in the header. (The
// Emscripten branch has its own definition, because the two sides of the #ifdef
// compile separately.)
static void (*aviso401)(const char *url);
void rede_avisar_401(void (*f)(const char *url)) { aviso401 = f; }

static void *(*curl_init)(void);
static int   (*curl_setopt)(void *, int, ...);
static int   (*curl_perform)(void *);
static void  (*curl_cleanup)(void *);
static int   (*curl_global)(long);
static void *(*slist_append)(void *, const char *);
static void  (*slist_free)(void *);
static int   (*curl_getinfo)(void *, int, ...);
static void  (*curl_reset)(void *);
static int    pronto;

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
// Bonus: `curl_easy_cleanup` was where OpenSSL 1.0 died (see prepararOpenSSL);
// now it only runs at the end of the thread.
static pthread_key_t handleChave;
static pthread_once_t handleUma = PTHREAD_ONCE_INIT;
static void handleSoltar(void *c) { if (c && curl_cleanup) curl_cleanup(c); }
static void handleCriarChave(void) { pthread_key_create(&handleChave, handleSoltar); }
// HOW MANY CONNECTIONS EACH THREAD KEEPS. The libcurl default is 5, and an art
// thread talks to more hosts than that in a single round: metahub, TMDB's api
// and image, Trakt's api and media, tv.apple.com and mzstatic, Kitsu. With 5
// the LRU closes precisely the connection that will be used for the next
// title, and the reuse turns into a new connection again. 10 covers the art
// hosts of one round; there are 4 art threads on the LG (40 idle sockets in the
// worst case, a few KB of TLS state each), and the server closes whatever sits
// idle.
#define REDE_CONEXOES_POR_FIO 10L

// A TOO-IDLE CONNECTION IS NOT REUSED (24/09/2026).
//
// A connection kept in the cache can die WITHOUT WARNING: the router's NAT
// forgets the entry, the server vanishes, the TV's Wi-Fi switches channel.
// Without a FIN or RST libcurl has no way to know — its check is "did the
// socket become readable?" — and it sends the request through it. Nobody
// answers, and the request waits the WHOLE deadline (curl 28).
// tests/rede_parada.sh reproduces it: 4 s deadline, 4 s wait, NULL.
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
#define REDE_OCIOSO_PADRAO_MS 20000UL
static unsigned long ociosoMaxMs = REDE_OCIOSO_PADRAO_MS;
#define REDE_HOSTS_POR_FIO 16
typedef struct { char h[96]; unsigned long ms; } UsoHost;
static _Thread_local UsoHost usoHost[REDE_HOSTS_POR_FIO];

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
static void hostsEsquecer(void) { memset(usoHost, 0, sizeof usoHost); }
static void hostUsado(const char *url, unsigned long agora) {
  char h[96];
  int i, velho = 0;
  hostDaUrl(url, h, sizeof h);
  if (!h[0]) return;
  for (i = 0; i < REDE_HOSTS_POR_FIO; i++) {
    if (!strcmp(usoHost[i].h, h)) { usoHost[i].ms = agora; return; }
    if (usoHost[i].ms < usoHost[velho].ms) velho = i;
  }
  snprintf(usoHost[velho].h, sizeof usoHost[velho].h, "%s", h);
  usoHost[velho].ms = agora;
}
// 1 = the thread has already talked to this host and the kept connection has
// been idle for longer than the limit.
static int hostOcioso(const char *url, unsigned long agora) {
  char h[96];
  int i;
  if (!ociosoMaxMs) return 0;
  hostDaUrl(url, h, sizeof h);
  if (!h[0]) return 0;
  for (i = 0; i < REDE_HOSTS_POR_FIO; i++)
    if (usoHost[i].ms && !strcmp(usoHost[i].h, h))
      return agora - usoHost[i].ms > ociosoMaxMs;
  return 0;
}

static void *pegarHandle(const char *url) {
  void *c;
  if (!curl_reset) return curl_init();     // libcurl without reset: as before
  pthread_once(&handleUma, handleCriarChave);
  c = pthread_getspecific(handleChave);
  if (c && hostOcioso(url, redeAgoraMs())) {
    curl_cleanup(c);
    pthread_setspecific(handleChave, NULL);
    hostsEsquecer();
    c = NULL;
  }
  if (c) curl_reset(c);
  else {
    c = curl_init();
    if (c) pthread_setspecific(handleChave, c);
  }
  // After the reset: curl_easy_reset takes MAXCONNECTS back to the default.
  if (c) curl_setopt(c, OPT_MAXCONNECTS, REDE_CONEXOES_POR_FIO);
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
static void soltarHandleR(void *c, int r, const char *url) {
  if (!curl_reset) { curl_cleanup(c); return; }
  if (r != 0) {
    curl_cleanup(c);
    pthread_setspecific(handleChave, NULL);
    hostsEsquecer();
    return;
  }
  { unsigned long agora = redeAgoraMs();
    char *fim = NULL;
    hostUsado(url, agora);
    if (curl_getinfo && !curl_getinfo(c, INFO_URL_FINAL, &fim) && fim) hostUsado(fim, agora); }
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
// (rede_baixar_interno2).
// KEEPALIVE: probes the idle connection in the cache every 15 s, which keeps
// the NAT entry alive and makes a dead one error on the socket (libcurl
// discards it without trying to send anything through it).
static unsigned long conexaoMs(unsigned long prazoMs) {
  unsigned long m = prazoMs / 2;
  if (m < 2000) m = 2000;
  if (m > 5000) m = 5000;
  return m < prazoMs ? m : prazoMs;
}
static void opcoesComuns(void *c, unsigned long prazoMs) {
  curl_setopt(c, OPT_TIMEOUT_MS, (long)prazoMs);
  curl_setopt(c, OPT_CONNECTTIMEOUT_MS, (long)conexaoMs(prazoMs));
  // The app runs with threads; without NOSIGNAL libcurl uses alarms for the DNS
  // timeout and can bring down the whole process from a secondary thread.
  curl_setopt(c, OPT_NOSIGNAL, (long)1);
  curl_setopt(c, OPT_TCP_KEEPALIVE, (long)1);
  curl_setopt(c, OPT_TCP_KEEPIDLE, (long)15);
  curl_setopt(c, OPT_TCP_KEEPINTVL, (long)5);
  // The addons are served by hosts with chains that this 2019 device does not
  // know; its CA bundle is factory-made and is not updated. Verifying would
  // refuse the owner's legitimate sources. The content is public media and the
  // choice is written here on purpose.
  curl_setopt(c, OPT_SSL_VERIFYPEER, (long)0);
  curl_setopt(c, OPT_SSL_VERIFYHOST, (long)0);
  curl_setopt(c, OPT_USERAGENT, "Nuvio/1.0 (webOS)");
}

// PROGRESS WATCHDOG. libcurl calls this at least once per second during the
// transfer, whether a byte arrives or not.
//  - STALLED BODY: the response started and no new byte arrived in `paradoMs`
//    — a connection dead in the middle of the body. Without this the request
//    waited the whole deadline; with it, it aborts (curl 42) and
//    rede_baixar_interno2 repeats on a new connection with what is left of the
//    deadline. It only counts AFTER the first byte of the body: before it the
//    server may just be thinking (an addon catalog takes seconds to build).
//  - CANCELLATION: the receiver only saw the cancellation when a byte arrived;
//    a stalled connection never cancelled.
typedef struct {
  unsigned long ultimoMs, paradoMs;
  long long visto;
  int parou;
} Vigia;
static int vigiar(void *u, long long dlTotal, long long dlAgora,
                  long long ulTotal, long long ulAgora) {
  Vigia *v = (Vigia *)u;
  unsigned long agora = redeAgoraMs();
  (void)dlTotal; (void)ulTotal; (void)ulAgora;
  if (redeCancelLocal && *redeCancelLocal) { redeCancelouLocal = 1; return 1; }
  if (dlAgora > v->visto) { v->visto = dlAgora; v->ultimoMs = agora; return 0; }
  if (v->visto > 0 && v->paradoMs && agora - v->ultimoMs > v->paradoMs) {
    v->parou = 1;
    return 1;
  }
  return 0;
}
static unsigned long paradoMsDe(unsigned long prazoMs) {
  unsigned long m = prazoMs / 3;
  if (m < 2000) m = 2000;
  if (m > 8000) m = 8000;
  return m;
}
static void ligarVigia(void *c, Vigia *v, unsigned long prazoMs) {
  memset(v, 0, sizeof *v);
  v->paradoMs = paradoMsDe(prazoMs);
  v->ultimoMs = redeAgoraMs();
  curl_setopt(c, OPT_XFERINFOFUNCTION, vigiar);
  curl_setopt(c, OPT_XFERINFODATA, v);
  curl_setopt(c, OPT_NOPROGRESS, (long)0);
}

typedef struct { char *p; size_t n; } Balde;

static char *rede_baixar_interno(const char *url, int segundos, long *tam,
                                 const char *const *cab);
static char *rede_baixar_interno2(const char *url, int segundos, long *tam,
                                  const char *const *cab, int *status,
                                  char *etag, unsigned tamEtag);

// Where the response's ETag is noted, when someone asked for it.
typedef struct { char *dst; unsigned tam; } CacaCab;
// Where the TOTAL size from a Content-Range header goes (rede_baixar_faixa_total).
static _Thread_local long long *redeTotalDst;

// libcurl delivers ONE header line per call, with the CRLF at the end. Only the
// ETag matters; returning fewer bytes than it received would abort the
// transfer, so the return is always the full size.
static size_t receberCab(void *dados, size_t tam, size_t qtd, void *u) {
  CacaCab *c = (CacaCab *)u;
  const char *s = (const char *)dados;
  size_t bytes = tam * qtd, n;
  // "Content-Range: bytes 0-65535/1234567890": the part after the slash.
  if (redeTotalDst && bytes > 14 && !strncasecmp(s, "content-range:", 14)) {
    const char *barra = memchr(s, '/', bytes);
    if (barra && barra[1] >= '0' && barra[1] <= '9') *redeTotalDst = strtoll(barra + 1, NULL, 10);
  }
  if (c && c->dst && c->tam > 1 && bytes > 5 && !strncasecmp(s, "etag:", 5)) {
    s += 5; bytes -= 5;
    while (bytes && (*s == ' ' || *s == '\t')) { s++; bytes--; }
    while (bytes && (s[bytes - 1] == '\r' || s[bytes - 1] == '\n' ||
                     s[bytes - 1] == ' ')) bytes--;
    n = bytes < (size_t)c->tam - 1 ? bytes : (size_t)c->tam - 1;
    memcpy(c->dst, s, n);
    c->dst[n] = 0;
  }
  return tam * qtd;
}

// Optional byte ceiling for the next transfer; 0 = no ceiling. It exists
// because a server that IGNORES the Range header answers 200 with the whole
// file, and in that case the requested header limits nothing.
_Thread_local long rede_teto = 0;

static size_t receber(void *dados, size_t tam, size_t qtd, void *u) {
  Balde *b = (Balde *)u;
  size_t bytes = tam * qtd;
  long limite = redeLimiteAtual();
  char *novo;
  if (redeCancelLocal && *redeCancelLocal) {
    redeCancelouLocal = 1;
    return 0;
  }
  if (limite > 0 && b->n >= (size_t)limite) {
    redeLimitouLocal = 1;
    return 0;
  }
  if (limite > 0 && b->n + bytes > (size_t)limite) {
    bytes = (size_t)limite - b->n;
    redeLimitouLocal = 1;
  }
  novo = realloc(b->p, b->n + bytes + 1);
  if (!novo) return 0;              // devolver 0 aborta a transferencia
  b->p = novo;
  memcpy(b->p + b->n, dados, bytes);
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
static pthread_mutex_t abrirTrava = PTHREAD_MUTEX_INITIALIZER;

// ---------------------------------------------------------------- OPENSSL 1.0
//
// OPENSSL 1.0 IS NOT SAFE BETWEEN THREADS ON ITS OWN, and this app uses it from
// a dozen of them. Whoever uses the library has to install two shims — a
// locking function and a thread-identity one — and libcurl's documentation says
// so in so many words. This app never installed them.
//
// MEASURED ON THE C9, and the trace leaves no doubt:
//   sk_is_sorted <- lh_delete <- RAND_poll <- ERR_remove_thread_state
//     <- libcurl (curl_easy_cleanup) <- rede_baixar_interno2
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
static pthread_mutex_t *sslTravas;
static int nSslTravas;

static void sslTravar(int modo, int n, const char *arq, int linha) {
  (void)arq; (void)linha;
  if (!sslTravas || n < 0 || n >= nSslTravas) return;
  if (modo & 1)  pthread_mutex_lock(&sslTravas[n]);   /* 1 = CRYPTO_LOCK */
  else           pthread_mutex_unlock(&sslTravas[n]);
}

static unsigned long sslIdDoFio(void) {
  // The id must be unique per thread and fit in an unsigned long. pthread_self is
  // a pointer on this app's platforms; the cast is the recipe OpenSSL's own
  // documentation uses.
  return (unsigned long)(uintptr_t)pthread_self();
}

// Called with abrirTrava held, only once.
static void prepararOpenSSL(void) {
  void *hc;
  int (*numLocks)(void);
  void (*setLocking)(void (*)(int, int, const char *, int));
  void (*setId)(unsigned long (*)(void));
  int i;
  static const char *nomes[] = { "libcrypto.so.1.0.0", "libcrypto.so.1.0.2",
                                 "libcrypto.so.10", "libcrypto.so.1",
                                 "libcrypto.so", NULL };
  if (sslTravas) return;
  hc = NULL;
  for (i = 0; nomes[i] && !hc; i++) hc = dlopen(nomes[i], RTLD_NOW);
  if (!hc) return;   // no separate libcrypto: nothing to do
  *(void **)(&numLocks)   = dlsym(hc, "CRYPTO_num_locks");
  *(void **)(&setLocking) = dlsym(hc, "CRYPTO_set_locking_callback");
  *(void **)(&setId)      = dlsym(hc, "CRYPTO_set_id_callback");
  if (!numLocks || !setLocking) return;   // 1.1+: ela se tranca sozinha
  nSslTravas = numLocks();
  if (nSslTravas < 1) return;
  sslTravas = (pthread_mutex_t *)malloc(sizeof(pthread_mutex_t) * (size_t)nSslTravas);
  if (!sslTravas) { nSslTravas = 0; return; }
  for (i = 0; i < nSslTravas; i++) pthread_mutex_init(&sslTravas[i], NULL);
  setLocking(sslTravar);
  if (setId) setId(sslIdDoFio);
  printf("[rede] OpenSSL 1.0 travado para %d regioes\n", nSslTravas);
  fflush(stdout);
}

static int abrir(void) {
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
  if (pronto == 1 || pronto == -1) return pronto > 0;
  pthread_mutex_lock(&abrirTrava);
  if (pronto == 1 || pronto == -1) { r = pronto > 0; pthread_mutex_unlock(&abrirTrava); return r; }
  pronto = -2;
  h = dlopen("libcurl.so.5", RTLD_NOW);
  if (!h) h = dlopen("libcurl.so.4", RTLD_NOW);
  if (!h) h = dlopen("libcurl.4.dylib", RTLD_NOW);   // Mac
  if (!h) h = dlopen("libcurl.dylib", RTLD_NOW);
  if (!h) { printf("[rede] sem libcurl: %s\n", dlerror());
            pronto = -1; pthread_mutex_unlock(&abrirTrava); return 0; }
  *(void **)(&curl_init)    = dlsym(h, "curl_easy_init");
  *(void **)(&curl_setopt)  = dlsym(h, "curl_easy_setopt");
  *(void **)(&curl_perform) = dlsym(h, "curl_easy_perform");
  *(void **)(&curl_cleanup) = dlsym(h, "curl_easy_cleanup");
  *(void **)(&curl_global)  = dlsym(h, "curl_global_init");
  *(void **)(&slist_append) = dlsym(h, "curl_slist_append");
  *(void **)(&slist_free)   = dlsym(h, "curl_slist_free_all");
  *(void **)(&curl_getinfo) = dlsym(h, "curl_easy_getinfo");
  // THE REUSE NEVER WORKED UNTIL NOW (23/09/2026). pegarHandle and soltarHandle
  // have existed since 5eb8bd2, but this dlsym did not: `curl_reset` stayed
  // NULL, and the "libcurl without reset: as before" branch created and
  // destroyed a handle per request — new connection, DNS and a full TLS
  // handshake on EVERY image and EVERY API call. MEASURED on the C9 with the
  // TV's curl (same libcurl 7.53.1): api.themoviedb.org 650-740 ms with a new
  // connection x 190-230 ms reused; image.tmdb.org w1280 1.14-1.19 s x 0.32 s.
  // Report 1669 matched the new-connection number: tmdb resolves 646 ms and
  // download 1116 ms per art.
  // REUSE ON, but only for a clean transfer (soltarHandleR).
  // NUVIO_REDE_REUSO=0 turns it off for good, to compare on a TV with a problem.
  { const char *r = getenv("NUVIO_REDE_REUSO");
    if (!(r && r[0] == '0')) *(void **)(&curl_reset) = dlsym(h, "curl_easy_reset"); }
  { const char *o = getenv("NUVIO_REDE_OCIOSO_MS");
    if (o && *o) ociosoMaxMs = strtoul(o, NULL, 10); }
  if (!curl_init || !curl_setopt || !curl_perform) {
    printf("[rede] libcurl sem os simbolos esperados\n");
    pronto = -1;
    pthread_mutex_unlock(&abrirTrava);
    return 0;
  }
  if (curl_global) curl_global(3 /* CURL_GLOBAL_DEFAULT */);
  // AFTER global_init and BEFORE releasing the lock: from here on any thread can
  // enter curl_easy_perform, and that is where OpenSSL starts to be used.
  prepararOpenSSL();
  pronto = 1;
  pthread_mutex_unlock(&abrirTrava);
  return 1;
}

void rede_preparar(void) { abrir(); }

char *rede_baixar_bin(const char *url, int segundos, long *tam) {
  return rede_baixar_interno(url, segundos, tam, NULL);
}

char *rede_baixar(const char *url, int segundos) {
  return rede_baixar_interno(url, segundos, NULL, NULL);
}

// ONE Range request (the chunked loop is rede_baixar_trecho_st, at the end of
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
static char *trechoUmaVez(const char *url, int segundos, long ini, long fim,
                          long *tam, int *status, int *erro,
                          char *final, unsigned tamFinal) {
  char faixa[80];
  const char *cab[2];
  char *r;
  int st = 0;
  if (final && tamFinal) final[0] = 0;
  snprintf(faixa, sizeof faixa, "Range: bytes=%ld-%ld", ini, fim);
  cab[0] = faixa; cab[1] = NULL;
  redeCurlLocal = 0;
  rede_teto = fim - ini + 1;
  redeFinalDst = final; redeFinalTam = final ? tamFinal : 0;
  redeParcialOk = 1;
  // With `status` interno2 returns the body of a 4xx (it is Supabase's contract);
  // here it is discarded, but the code stays with the caller.
  r = rede_baixar_interno2(url, segundos, tam, cab, &st, NULL, 0);
  redeParcialOk = 0;
  redeFinalDst = NULL; redeFinalTam = 0;
  rede_teto = 0;
  if (status) *status = st;
  if (erro) *erro = redeCurlLocal;
  if (r && (st < 200 || st >= 300)) {
    char seg[120];
    printf("[rede] HTTP %d em %s\n", st, rede_url_publica(url, seg, sizeof seg));
    fflush(stdout);
    free(r); r = NULL;
    if (tam) *tam = 0;
  }
  return r;
}

char *rede_baixar_com(const char *url, int segundos, const char *const *cab) {
  return rede_baixar_interno(url, segundos, NULL, cab);
}

char *rede_baixar_st(const char *url, int segundos, const char *const *cab,
                     int *status) {
  return rede_baixar_interno2(url, segundos, NULL, cab, status, NULL, 0);
}

char *rede_baixar_etag(const char *url, int segundos, const char *const *cab,
                       int *status, char *etag, unsigned tamEtag) {
  return rede_baixar_interno2(url, segundos, NULL, cab, status, etag, tamEtag);
}

char *rede_baixar_faixa_total(const char *url, int segundos, const char *const *cab,
                              const char *faixa, long *tam, long long *total) {
  const char *cabs[24];
  char linha[96];
  long long tot = -1;
  int n = 0, st = 0;
  char *r;
  if (tam) *tam = 0;
  if (total) *total = -1;
  for (; cab && cab[n] && n < 22; n++) cabs[n] = cab[n];
  snprintf(linha, sizeof linha, "Range: %s", faixa ? faixa : "bytes=0-0");
  cabs[n++] = linha; cabs[n] = NULL;
  redeTotalDst = &tot;
  // A server that ignores the Range would send the whole file.
  rede_teto = 1L << 20;
  r = rede_baixar_interno2(url, segundos, tam, cabs, &st, NULL, 0);
  rede_teto = 0;
  redeTotalDst = NULL;
  if (r && st != 206) { free(r); r = NULL; if (tam) *tam = 0; }
  if (total) *total = tot;
  return r;
}

static char *rede_baixar_interno(const char *url, int segundos, long *tam,
                                 const char *const *cab) {
  return rede_baixar_interno2(url, segundos, tam, cab, NULL, NULL, 0);
}

// SECOND ATTEMPT ON A NEW CONNECTION (24/09/2026), only for a TRANSPORT failure
// that brought nothing — and only if there is deadline left. A connection that
// did not open in time (CONNECTTIMEOUT, see opcoesComuns), refused, TLS that
// dropped midway, a reused connection that died without a response, and the
// stalled body (watchdog). What ALREADY cost the whole deadline does not
// repeat: the deadline belongs to the request, not to each attempt, and the
// caller still knows how long it will wait at most. A deliberate cut (ceiling,
// curl 23), cancellation and an HTTP error response never repeat.
static int valeRepetir(int r, const Vigia *v, size_t bytes) {
  if (redeCancelouLocal) return 0;
  if (r == 42) return v->parou;            // vigia: corpo parado
  if (bytes > 0) return 0;
  return r == 7 || r == 28 || r == 35 || r == 52 || r == 55 || r == 56;
}

static char *rede_baixar_interno2(const char *url, int segundos, long *tam,
                                  const char *const *cab, int *status,
                                  char *etag, unsigned tamEtag) {
  Balde b = { NULL, 0 };
  CacaCab caca;
  Vigia vigia;
  void *c, *lista = NULL;
  int r = 0, tentativa, reusada = 0;
  unsigned long inicio, prazoMs, gasto = 0;
  caca.dst = (etag && tamEtag > 1) ? etag : NULL;
  caca.tam = tamEtag;
  if (etag && tamEtag) etag[0] = 0;
  if (status) *status = 0;
  if (!url || !*url || !abrir()) return NULL;
  inicio = redeAgoraMs();
  prazoMs = (unsigned long)(segundos > 0 ? segundos : 30) * 1000UL;
  for (tentativa = 0; ; tentativa++) {
    unsigned long resta = prazoMs - gasto;
    c = pegarHandle(url);
    if (!c) return NULL;
    curl_setopt(c, OPT_URL, url);
    // ONLY WHEN SOMEONE ASKED. The handle is reused per thread (pegarHandle) and
    // curl_easy_reset clears the options between requests, so leaving the
    // receiver installed here does not spill into the same thread's next
    // request — but there is also no reason to pay for a call per header on
    // every image download.
    if (caca.dst || redeTotalDst) {
      curl_setopt(c, OPT_HEADERFUNCTION, receberCab);
      curl_setopt(c, OPT_HEADERDATA, &caca);
    }
    curl_setopt(c, OPT_WRITEFUNCTION, receber);
    curl_setopt(c, OPT_WRITEDATA, &b);
    curl_setopt(c, OPT_FOLLOWLOCATION, (long)1);
    opcoesComuns(c, resta);
    ligarVigia(c, &vigia, prazoMs);
    curl_setopt(c, OPT_ACCEPT_ENCODING, "");   // "" = all the ones the lib supports
    if (cab && slist_append) {
      int k;
      for (k = 0; cab[k]; k++) lista = slist_append(lista, cab[k]);
      if (lista) curl_setopt(c, OPT_HTTPHEADER, lista);
    }
    r = curl_perform(c);
    { long novas = -1;
      if (curl_getinfo) curl_getinfo(c, INFO_NUM_CONNECTS, &novas);
      reusada = novas == 0; }
    gasto = redeAgoraMs() - inicio;
    if (tentativa == 0 && r != 0 && valeRepetir(r, &vigia, b.n) &&
        gasto + 1000 < prazoMs) {
      char seg[120];
      printf("[rede] curl %d em %s (conexao %s, %ld bytes, %lu ms): de novo em conexao nova\n",
             r, rede_url_publica(url, seg, sizeof seg), reusada ? "reusada" : "nova",
             (long)b.n, gasto);
      fflush(stdout);
      if (lista) { curl_setopt(c, OPT_HTTPHEADER, (void *)0); if (slist_free) slist_free(lista); lista = NULL; }
      soltarHandleR(c, r, url);            // r != 0: descarta o handle
      free(b.p);
      b.p = NULL; b.n = 0;
      if (etag && tamEtag) etag[0] = 0;
      continue;
    }
    break;
  }
  if (r == 42 && vigia.parou) r = 28;      // for the caller, and deadline
  redeCurlLocal = r;
  if (redeFinalDst && redeFinalTam && curl_getinfo) {
    char *fim = NULL;
    curl_getinfo(c, INFO_URL_FINAL, &fim);
    snprintf(redeFinalDst, redeFinalTam, "%s", fim ? fim : "");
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
    if (http == 401 && aviso401) aviso401(url);
    if (!r && http >= 400 && !status) {
      if (lista) { curl_setopt(c, OPT_HTTPHEADER, (void *)0); if (slist_free) slist_free(lista); }
      soltarHandleR(c, r, url);
      free(b.p);
      { char seg[120];
        printf("[rede] HTTP %ld em %s\n", http, rede_url_publica(url, seg, sizeof seg)); }
      fflush(stdout);
      return NULL;
    } }
  if (lista) { curl_setopt(c, OPT_HTTPHEADER, (void *)0); if (slist_free) slist_free(lista); }
  soltarHandleR(c, r, url);
  // 23 = CURLE_WRITE_ERROR. When there is a ceiling, it is the EXPECTED result:
  // the receiver deliberately returns fewer bytes to cut the connection as soon
  // as it fills. In that case what already came is exactly what was wanted —
  // treating it as a failure would throw away the whole header we just
  // downloaded.
  if (redeCancelouLocal) {
    free(b.p);
    return NULL;
  }
  if (r == 23 && redeLimiteAtual() > 0 && b.n > 0) r = 0;
  // CUT IN THE MIDDLE OF THE 206 (#92): Real-Debrid's CDN answers 206 to the
  // 256 KB Range and closes the connection after 77465 bytes, always. What came
  // is the true beginning of the requested chunk: it stays, with the code in
  // redeCurlLocal, and whoever turned on redeParcialOk (trechoUmaVez) asks for
  // the rest. The handle was already discarded above (r != 0), along with the
  // dead connection.
  if ((r == 18 || r == 56) && redeParcialOk && b.n > 0 && status && *status == 206) {
    char seg[120];
    printf("[rede] corte %d em %s (conexao %s, %ld bytes, %lu ms): fica o que veio\n", r,
           rede_url_publica(url, seg, sizeof seg), reusada ? "reusada" : "nova",
           (long)b.n, gasto);
    fflush(stdout);
    redeBytesLocal = (long)b.n;
    if (tam) *tam = (long)b.n;
    return b.p;
  }
  // THE REST OF THE STORY in the log: which connection it went through, how much
  // came and how long it waited. "falha 28" alone does not separate a dead
  // connection (reused, 0 bytes), a slow network (bytes > 0, whole deadline) and
  // DNS/connection that did not open (new, 0 bytes). The start of the line stays
  // the same for whoever already searches for it.
  if (r != 0) { char seg[120]; free(b.p);
    printf("[rede] falha %d em %s (conexao %s, %ld bytes, %lu ms%s)\n", r,
           rede_url_publica(url, seg, sizeof seg), reusada ? "reusada" : "nova",
           (long)b.n, gasto, tentativa ? ", 2a tentativa" : "");
    fflush(stdout);
    return NULL; }
  redeBytesLocal = (long)b.n;
  if (tam) *tam = (long)b.n;
  return b.p;
}

int rede_url_final(const char *url, int segundos, char *dst, unsigned tam) {
  Balde b = { NULL, 0 };
  void *c;
  char *fim = NULL;
  int r;
  if (!url || !*url || !abrir() || !curl_getinfo) return 0;
  c = pegarHandle(url);
  if (!c) return 0;
  curl_setopt(c, OPT_URL, url);
  curl_setopt(c, OPT_WRITEFUNCTION, receber);
  curl_setopt(c, OPT_WRITEDATA, &b);
  curl_setopt(c, OPT_FOLLOWLOCATION, (long)1);
  opcoesComuns(c, (unsigned long)(segundos > 0 ? segundos : 20) * 1000UL);
  // A tiny chunk instead of HEAD: several debrid servers answer HEAD with 405 or
  // lie about the redirect, but they honor Range.
  curl_setopt(c, OPT_RANGE, "0-64");
  r = curl_perform(c);
  if (!r) curl_getinfo(c, INFO_URL_FINAL, &fim);
  if (!r && fim) snprintf(dst, tam, "%s", fim);
  // SAY WHY IT FAILED. The caller (streams.c) only printed "N nao resolveu", and
  // "nao resolveu" covers very different things: a host that does not exist (6),
  // connection refused (7), timeout (28), TLS (35, 60) and HTTP 4xx/5xx from the
  // source's own server. Without separating them, every "it doesn't play" report
  // becomes guesswork — and that is exactly where this one got stuck.
  if (r || !fim) {
    long http = 0;
    char seg[120];
    curl_getinfo(c, INFO_RESPONSE_CODE, &http);
    printf("[rede] url final falhou: curl %d, HTTP %ld em %s\n", r, http,
           rede_url_publica(url, seg, sizeof seg));
    fflush(stdout);
  }
  soltarHandleR(c, r, url);
  free(b.p);
  return (!r && fim) ? 1 : 0;
}

char *rede_postar(const char *url, int segundos, const char *const *cab,
                  const char *corpo) {
  return rede_postar_st(url, segundos, cab, corpo, NULL);
}

// DELETE via CUSTOMREQUEST, and not via OPT_POST: Trakt only removes an item
// from the resume bar by DELETE /sync/playback/:id. See trakt_playback_remover.
char *rede_apagar(const char *url, int segundos, const char *const *cab,
                  int *status) {
  Balde b = { NULL, 0 };
  void *c, *lista = NULL;
  int r;
  if (status) *status = 0;
  if (!url || !*url || !abrir()) return NULL;
  c = pegarHandle(url);
  if (!c) return NULL;
  curl_setopt(c, OPT_URL, url);
  curl_setopt(c, OPT_WRITEFUNCTION, receber);
  curl_setopt(c, OPT_WRITEDATA, &b);
  opcoesComuns(c, (unsigned long)(segundos > 0 ? segundos : 20) * 1000UL);
  curl_setopt(c, OPT_CUSTOMREQUEST, "DELETE");
  if (slist_append) {
    int k;
    for (k = 0; cab && cab[k]; k++) lista = slist_append(lista, cab[k]);
    if (lista) curl_setopt(c, OPT_HTTPHEADER, lista);
  }
  r = curl_perform(c);
  { long h = 0;
    if (!r && curl_getinfo) curl_getinfo(c, INFO_RESPONSE_CODE, &h);
    if (status) *status = (int)h;
    if (h == 401 && aviso401) aviso401(url); }
  if (lista) { curl_setopt(c, OPT_HTTPHEADER, (void *)0); if (slist_free) slist_free(lista); }
  soltarHandleR(c, r, url);
  if (r != 0) { free(b.p); return NULL; }
  // 204 without a body is the NORMAL response of an accepted DELETE: returning
  // NULL there would make the caller read success as a transport failure.
  if (!b.p) return strdup("");
  return b.p;
}

char *rede_postar_st(const char *url, int segundos, const char *const *cab,
                     const char *corpo, int *status) {
  Balde b = { NULL, 0 };
  void *c, *lista = NULL;
  int r;
  if (status) *status = 0;
  if (!url || !*url || !abrir()) return NULL;
  c = pegarHandle(url);
  if (!c) return NULL;
  curl_setopt(c, OPT_URL, url);
  curl_setopt(c, OPT_WRITEFUNCTION, receber);
  curl_setopt(c, OPT_WRITEDATA, &b);
  opcoesComuns(c, (unsigned long)(segundos > 0 ? segundos : 20) * 1000UL);
  curl_setopt(c, OPT_POST, (long)1);
  curl_setopt(c, OPT_POSTFIELDS, corpo ? corpo : "");
  if (slist_append) {
    int k;
    // JSON is the default (Supabase, Trakt); whoever sends their own Content-Type
    // (Real-Debrid wants form-urlencoded) does not get a second one.
    { int temCt = 0;
      for (k = 0; cab && cab[k]; k++) if (!strncasecmp(cab[k], "Content-Type:", 13)) temCt = 1;
      if (!temCt) lista = slist_append(lista, "Content-Type: application/json"); }
    for (k = 0; cab && cab[k]; k++) lista = slist_append(lista, cab[k]);
    if (lista) curl_setopt(c, OPT_HTTPHEADER, lista);
  }
  r = curl_perform(c);
  // The code comes out BEFORE the cleanup: after it the handle no longer exists.
  { long codigo = 0;
    if (!r && curl_getinfo) curl_getinfo(c, INFO_RESPONSE_CODE, &codigo);
    if (status) *status = (int)codigo;
    if (codigo == 401 && aviso401) aviso401(url); }
  if (lista) { curl_setopt(c, OPT_HTTPHEADER, (void *)0); if (slist_free) slist_free(lista); }
  soltarHandleR(c, r, url);
  // A TRANSPORT failure (r != 0) is still NULL — there was no response at all.
  // The body of a 4xx, on the contrary, is returned: that is where PostgREST
  // explains what was missing.
  if (r != 0) { free(b.p); return NULL; }
  return b.p ? b.p : strdup("");
}

// ------------------------------------------------------------ THROUGHPUT (curl)
//
// See rede_medir_vazao in rede.h. A receiver that COUNTS and discards, with a
// bucket of bytes per second since the first byte of the body. The cut (full
// window, byte ceiling, cancellation) is deliberate: the receiver returns 0 and
// libcurl aborts with 23 (or 42 by the watchdog), and the handle leaves the
// cache as on every cut (soltarHandleR with r != 0) — a connection aborted in
// the middle of a gigabytes-long body is never reused.
#define VAZ_SEG_BALDES 64
typedef struct {
  unsigned long pedido, t0, janelaMs, ultimo;
  long long bytes, maxBytes;
  long long balde[VAZ_SEG_BALDES];
  int status, porJanela, porTeto, cancelou;
  volatile int *cancel;
} Contador;

// Status line of EACH response ("HTTP/1.1 302", then "HTTP/1.1 206"): the last
// one counts. The body of a 4xx/5xx is not a measurement of anything.
static size_t contadorCab(void *dados, size_t tam, size_t qtd, void *u) {
  Contador *c = (Contador *)u;
  const char *s = (const char *)dados;
  size_t b = tam * qtd;
  if (b > 9 && !strncmp(s, "HTTP/", 5)) {
    const char *p = memchr(s, ' ', b);
    if (p) c->status = atoi(p + 1);
  }
  return b;
}

static size_t contadorCorpo(void *dados, size_t tam, size_t qtd, void *u) {
  Contador *c = (Contador *)u;
  size_t b = tam * qtd;
  unsigned long agora = redeAgoraMs(), el;
  (void)dados;
  if (c->status >= 400) return 0;
  if (c->cancel && *c->cancel) { c->cancelou = 1; return 0; }
  if (!c->t0) c->t0 = agora;
  el = agora - c->t0;
  if (el >= c->janelaMs) { c->porJanela = 1; return 0; }
  if (el / 1000UL < VAZ_SEG_BALDES) c->balde[el / 1000UL] += (long long)b;
  c->bytes += (long long)b;
  c->ultimo = agora;
  if (c->maxBytes > 0 && c->bytes >= c->maxBytes) { c->porTeto = 1; return 0; }
  return b;
}

// Called ~1x/s even without a byte: it is what closes the window of a STALLED
// body.
static int contadorVigia(void *u, long long dt, long long dn, long long ut, long long un) {
  Contador *c = (Contador *)u;
  (void)dt; (void)dn; (void)ut; (void)un;
  if (c->cancel && *c->cancel) { c->cancelou = 1; return 1; }
  if (c->t0 && redeAgoraMs() - c->t0 >= c->janelaMs) { c->porJanela = 1; return 1; }
  return 0;
}

int rede_medir_vazao(const char *url, const char *const *cab, int segundos,
                     long inicio, long long maxBytes, volatile int *cancelado,
                     int *kbps, int nMax, RedeVazao *res,
                     char *final, unsigned tamFinal) {
  static const Contador vazio;
  Contador ct = vazio;
  char faixa[40];
  void *c, *lista = NULL;
  int r, k, nSeg = 0;
  unsigned long el = 0;
  if (res) memset(res, 0, sizeof *res);
  if (final && tamFinal) final[0] = 0;
  if (!url || !*url || !abrir()) { if (res) res->erro = 2; return 0; }
  if (segundos < 1) segundos = 1;
  ct.janelaMs = (unsigned long)segundos * 1000UL;
  ct.maxBytes = maxBytes;
  ct.cancel = cancelado;
  ct.pedido = redeAgoraMs();
  c = pegarHandle(url);
  if (!c) { if (res) res->erro = 2; return 0; }
  curl_setopt(c, OPT_URL, url);
  curl_setopt(c, OPT_WRITEFUNCTION, contadorCorpo);
  curl_setopt(c, OPT_WRITEDATA, &ct);
  curl_setopt(c, OPT_HEADERFUNCTION, contadorCab);
  curl_setopt(c, OPT_HEADERDATA, &ct);
  curl_setopt(c, OPT_FOLLOWLOCATION, (long)1);
  // Deadline: the window plus 8 s for DNS, TLS, redirects and the first byte. The
  // conexaoMs of opcoesComuns stays at the 5 s ceiling.
  opcoesComuns(c, ct.janelaMs + 8000UL);
  curl_setopt(c, OPT_XFERINFOFUNCTION, contadorVigia);
  curl_setopt(c, OPT_XFERINFODATA, &ct);
  curl_setopt(c, OPT_NOPROGRESS, (long)0);
  // No ACCEPT_ENCODING: the throughput that matters is that of the file as the
  // player receives it, without any CDN gzip in between.
  if (inicio > 0) {
    snprintf(faixa, sizeof faixa, "%ld-", inicio);
    curl_setopt(c, OPT_RANGE, faixa);
  }
  if (cab && slist_append) {
    for (k = 0; cab[k]; k++) lista = slist_append(lista, cab[k]);
    if (lista) curl_setopt(c, OPT_HTTPHEADER, lista);
  }
  r = curl_perform(c);
  { long http = 0;
    if (curl_getinfo) curl_getinfo(c, INFO_RESPONSE_CODE, &http);
    if (http > 0) ct.status = (int)http; }
  if (final && tamFinal && curl_getinfo) {
    char *fim = NULL;
    curl_getinfo(c, INFO_URL_FINAL, &fim);
    snprintf(final, tamFinal, "%s", fim ? fim : "");
  }
  if (lista) { curl_setopt(c, OPT_HTTPHEADER, (void *)0); if (slist_free) slist_free(lista); }
  soltarHandleR(c, r, url);
  // A deliberate cut is not an error; neither is an exceeded deadline or a file
  // that ended with bytes in hand (the measurement is what came up to there).
  if (ct.porJanela || ct.porTeto || ((r == 28 || r == 18) && ct.bytes > 0)) r = 0;
  if (ct.t0) el = ct.porJanela ? ct.janelaMs : (ct.ultimo ? ct.ultimo : ct.t0) - ct.t0;
  if (kbps && nMax > 0 && ct.bytes > 0 && !ct.cancelou && ct.status < 400 && r == 0) {
    nSeg = (int)(el / 1000UL);
    if (nSeg > nMax) nSeg = nMax;
    if (nSeg > VAZ_SEG_BALDES) nSeg = VAZ_SEG_BALDES;
    for (k = 0; k < nSeg; k++) kbps[k] = (int)(ct.balde[k] * 8 / 1000);
    if (nSeg == 0) {
      // Less than 1 s of body: a single sample, at the average rate of what came.
      kbps[0] = (int)(ct.bytes * 8 / (long long)(el > 0 ? el : 1));
      nSeg = 1;
    }
  }
  if (res) {
    res->status = ct.status;
    res->erro = ct.cancelou ? 0 : r;
    res->bytes = ct.bytes;
    res->ms = el;
    res->esperaMs = ct.t0 ? ct.t0 - ct.pedido : 0;
    res->cancelado = ct.cancelou;
  }
  return nSeg;
}

#endif  /* __EMSCRIPTEN__ */

static unsigned long redeAgoraMs(void) {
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
//     least REDE_CORTE_MIN), remembered for the whole session: the following
//     requests already go out in chunks that fit, without a cut and with the
//     connection reused;
//   - rede_corte_host tells mkvass, which moves to ONE extra connection.
#define REDE_CORTE_MIN    (32L * 1024)
#define REDE_CORTE_HOSTS  8
// CUTS of a stretch before giving up. It counts only the chunk the server
// closed midway, not the one that already came out the size of the ceiling on
// purpose: a 5.6 MB fonts attachment (#92, fansub from the 25/09 report) is 176
// chunks of 32 KB, and the old limit of 32 CHUNKS made the stretch always fail,
// with no cut at all.
#define REDE_PEDACOS_MAX  32

// REST REFUSED (#92, v1.4.7, webOS 25 + Real-Debrid): after a cut, the request
// for the rest comes back with ZERO bytes in ~140 ms, every time, and the 2 s
// and 5 s attempts only repeat the refusal. Whoever calls reads this right
// after rede_baixar_trecho_st, ON THE SAME THREAD, to really back off.
static _Thread_local int redeRestoRecusado;
int rede_resto_recusado(void) { return redeRestoRecusado; }

typedef struct { char h[96]; long teto; } CorteHost;
static CorteHost corteHost[REDE_CORTE_HOSTS];
static int corteProx;
static pthread_mutex_t corteTrava = PTHREAD_MUTEX_INITIALIZER;

// "https://a.b:443" from "https://a.b:443/x?y": the scheme and the port count.
static void corteHostDe(const char *u, char *h, size_t n) {
  const char *p = u ? strstr(u, "://") : NULL;
  size_t k;
  h[0] = 0;
  if (!p || n == 0) return;
  k = (size_t)(p + 3 - u) + strcspn(p + 3, "/?#");
  if (k >= n) k = n - 1;
  memcpy(h, u, k);
  h[k] = 0;
}

long rede_corte_host(const char *url) {
  char h[96];
  long t = 0;
  int i;
  corteHostDe(url, h, sizeof h);
  if (!h[0]) return 0;
  pthread_mutex_lock(&corteTrava);
  for (i = 0; i < REDE_CORTE_HOSTS; i++)
    if (corteHost[i].teto && !strcmp(corteHost[i].h, h)) { t = corteHost[i].teto; break; }
  pthread_mutex_unlock(&corteTrava);
  return t;
}

// The host of `url` cut a 206 after `veio` bytes. It only LOWERS the ceiling.
static void corteAprender(const char *url, long veio) {
  char h[96], seg[120];
  long teto = (veio / (16L * 1024)) * (16L * 1024);
  int i, achou = -1, mudou = 0;
  if (teto < REDE_CORTE_MIN) teto = REDE_CORTE_MIN;
  corteHostDe(url, h, sizeof h);
  if (!h[0]) return;
  pthread_mutex_lock(&corteTrava);
  for (i = 0; i < REDE_CORTE_HOSTS; i++)
    if (corteHost[i].teto && !strcmp(corteHost[i].h, h)) { achou = i; break; }
  if (achou < 0) {
    achou = corteProx; corteProx = (corteProx + 1) % REDE_CORTE_HOSTS;
    snprintf(corteHost[achou].h, sizeof corteHost[achou].h, "%s", h);
    corteHost[achou].teto = teto; mudou = 1;
  } else if (teto < corteHost[achou].teto) { corteHost[achou].teto = teto; mudou = 1; }
  pthread_mutex_unlock(&corteTrava);
  if (mudou) {
    printf("[rede] %s corta Range em %ld bytes: pedidos de ate %ld KB neste host daqui em diante\n",
           rede_url_publica(url, seg, sizeof seg), veio, teto / 1024);
    fflush(stdout);
  }
}

char *rede_baixar_trecho_st(const char *url, int segundos, long ini, long fim,
                            long *tam, int *status, int *erro,
                            char *final, unsigned tamFinal) {
  unsigned long t0 = redeAgoraMs(),
                prazo = (unsigned long)(segundos > 0 ? segundos : 30) * 1000UL;
  long pedido = fim - ini + 1, veio = 0;
  char *buf = NULL;
  int st = 0, e = 0, pedacos = 0, cortes = 0;
  // `atual`: the address of the following chunks (the final one, after the first:
  // without paying for the redirect again). `fin`: the final of each response.
  char atual[4096], fin[4096];
  if (tam) *tam = 0;
  if (status) *status = 0;
  if (erro) *erro = 0;
  if (final && tamFinal) final[0] = 0;
  redeRestoRecusado = 0;
  if (!url || pedido <= 0) return trechoUmaVez(url, segundos, ini, fim, tam, status, erro, final, tamFinal);
  snprintf(atual, sizeof atual, "%s", url);
  for (;;) {
    long a = ini + veio, b = fim, n = 0, teto = rede_corte_host(atual);
    int seg = segundos, cortado;
    char *r;
    if (teto <= 0) teto = rede_corte_host(url);
    if (teto > 0 && b - a + 1 > teto) b = a + teto - 1;
    if (pedacos > 0) {
      unsigned long gasto = redeAgoraMs() - t0;
      if (gasto + 1000UL > prazo) { e = e ? e : 28; goto falhou; }
      seg = (int)((prazo - gasto + 999UL) / 1000UL);
    }
    r = trechoUmaVez(atual, seg, a, b, &n, &st, &e, fin, sizeof fin);
    pedacos++;
    if (pedacos == 1 && final && tamFinal) snprintf(final, tamFinal, "%s", fin);
    // Following chunk that failed without bringing ANYTHING, quickly (not the
    // deadline): the server refused the rest. The difference from "slow network"
    // is what decides the long backoff in mkvass.
    if (!r && veio > 0 && n == 0 && e != 28) redeRestoRecusado = 1;
    if (!r) goto falhou;
    // Without a 206 the server ignored the Range (200 with the start of the file):
    // on the first request that is the usual contract (the caller gets what
    // came); in the middle of a stretch already in chunks, what would come is
    // not the rest.
    if (st != 206) {
      if (pedacos == 1) { if (tam) *tam = n; if (status) *status = st; return r; }
      free(r); goto falhou;
    }
    cortado = e != 0;
    { char *nv = realloc(buf, (size_t)(veio + n + 1));
      if (!nv) { free(r); goto falhou; }
      buf = nv; memcpy(buf + veio, r, (size_t)n); veio += n; buf[veio] = 0; free(r); }
    if (cortado) {
      cortes++;
      corteAprender(atual, n);
      if (strcmp(atual, url)) corteAprender(url, n);
      printf("[rede] Range %ld+%ld: %ld de %ld bytes ate aqui, pedindo o resto (pedaco %d)\n",
             ini, pedido, veio, pedido, pedacos);
      fflush(stdout);
    }
    if (fin[0]) snprintf(atual, sizeof atual, "%s", fin);
    if (veio >= pedido) break;
    // Complete response and shorter than the request: the file ended.
    if (!cortado && n < b - a + 1) break;
    if (cortes >= REDE_PEDACOS_MAX) goto falhou;
  }
  if (tam) *tam = veio;
  if (status) *status = 206;
  return buf;
falhou:
  // No progress: what already came is lost (the caller asks for the stretch
  // again, and the learned ceiling makes the next request fit).
  if (veio > 0) {
    printf("[rede] Range %ld+%ld sem progresso depois de %ld bytes em %d pedaco(s) (HTTP %d, curl %d%s)\n",
           ini, pedido, veio, pedacos, st, e,
           redeRestoRecusado ? ", o servidor recusou o resto" : "");
    fflush(stdout);
  }
  free(buf);
  if (tam) *tam = 0;
  if (status) *status = st;
  if (erro) *erro = e ? e : (veio > 0 ? 18 : 0);
  return NULL;
}

char *rede_baixar_trecho(const char *url, int segundos, long ini, long fim,
                         long *tam) {
  return rede_baixar_trecho_st(url, segundos, ini, fim, tam, NULL, NULL, NULL, 0);
}

char *rede_baixar_medido(const char *url, int segundos,
                         const char *const *cabecalhos, RedeMedida *medida) {
  return rede_baixar_medido_controle(url, segundos, cabecalhos, NULL, medida);
}

char *rede_baixar_medido_controle(const char *url, int segundos,
                                  const char *const *cabecalhos,
                                  const RedeControle *controle,
                                  RedeMedida *medida) {
  int status = 0;
  unsigned long inicio = redeAgoraMs();
  char *corpo;
  long limite = controle ? controle->max_bytes : 0;
  volatile int *cancel = controle ? controle->cancelado : NULL;
  redeLimiteLocal = limite > 0 ? limite : 0;
  redeCancelLocal = cancel;
  redeLimitouLocal = 0;
  redeCancelouLocal = 0;
  redeBytesLocal = 0;
  corpo = rede_baixar_st(url, segundos, cabecalhos, &status);
  if (medida) {
    medida->status = status;
    medida->bytes = redeBytesLocal;
    medida->ms = redeAgoraMs() - inicio;
    medida->limitado = redeLimitouLocal;
    medida->cancelado = redeCancelouLocal;
  }
  redeLimiteLocal = 0;
  redeCancelLocal = NULL;
  redeLimitouLocal = 0;
  redeCancelouLocal = 0;
  redeBytesLocal = 0;
  return corpo;
}

char *rede_baixar_bin_medido_controle(const char *url, int segundos,
                                      const char *const *cabecalhos,
                                      const RedeControle *controle,
                                      long *tam, RedeMedida *medida) {
  int status = 0;
  unsigned long inicio = redeAgoraMs();
  char *corpo;
  long limite = controle ? controle->max_bytes : 0;
  volatile int *cancel = controle ? controle->cancelado : NULL;
  redeLimiteLocal = limite > 0 ? limite : 0;
  redeCancelLocal = cancel;
  redeLimitouLocal = 0;
  redeCancelouLocal = 0;
  redeBytesLocal = 0;
  corpo = rede_baixar_st(url, segundos, cabecalhos, &status);
  if (tam) *tam = redeBytesLocal;
  if (medida) {
    medida->status = status;
    medida->bytes = redeBytesLocal;
    medida->ms = redeAgoraMs() - inicio;
    medida->limitado = redeLimitouLocal;
    medida->cancelado = redeCancelouLocal;
  }
  redeLimiteLocal = 0;
  redeCancelLocal = NULL;
  redeLimitouLocal = 0;
  redeCancelouLocal = 0;
  redeBytesLocal = 0;
  return corpo;
}
