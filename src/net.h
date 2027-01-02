// Simple HTTP(S) fetch, into memory.
//
// Uses the DEVICE's libcurl via dlopen. Writing TLS by hand was out of the
// question and the SDK does not ship a libcurl to link against — but
// /usr/lib/libcurl.so.5 exists on the TV, and the addons only speak https. On
// the Mac it uses the system libcurl.
#ifndef NV_NET_H
#define NV_NET_H

#include <stddef.h>

typedef struct {
  int status;          // 0 = transport with no response
  long bytes;          // body received; -1 when not measured
  unsigned long ms;    // total request time
  int limited;        // 1 = o teto por requisicao foi atingido
  int cancelled;       // 1 = cancellation interrupted the transfer
} NetMeasure;

typedef struct {
  long max_bytes;             // 0 = no extra ceiling
  volatile int *cancelled;    // opcional; lido durante o recebimento
} NetControl;

// Downloads the whole `url` into a new buffer (NUL-terminated) and returns it;
// the caller frees it with free(). NULL on any failure. BLOCKS — call from a
// thread of its own, never from the draw loop.
char *net_download(const char *url, int seconds);

// Same, but for BINARY content: returns the size in *n. The version above is
// NUL-terminated and suits JSON; an image has zeros in the middle and strlen
// would lie.
char *net_download_bin(const char *url, int seconds, long *n);

#ifdef __EMSCRIPTEN__
// POST of a text/plain body with a BINARY response (size in *n; 4xx/5xx become
// NULL, as in net_download_bin). Only exists on Tizen, for the Xtream proxy
// (#112): the icon's url goes in the BODY, which the worker platform does not
// log, and an image with zeros in the middle comes back — net_post_st does
// not give the size. See tex_cache.c and server/recommendations/src/xtream.js.
char *net_post_bin(const char *url, int seconds, const char *body_text, long *n);
#endif

// With headers. `cabecalhos` is a NULL-terminated vector of ready-made lines
// ("Authorization: Bearer x"). It exists because of Trakt, which requires token
// and application key in a header — there is no way to pass them by URL.
char *net_download_with(const char *url, int seconds, const char *const *headers);

// Downloads ONLY ONE STRETCH, by Range header. Returns the size in *tam.
//
// It exists to read the header of an MKV without pulling the whole file: the
// LG pipeline returns "language":"(null)" on EVERY subtitle track (measured on
// a file with 43 subtitles — the audio comes with a language, the subtitle does
// not), and the only way to know the language is to read the container itself,
// which is what the browser does on its own in the web app.
//
// A server that ignores the Range returns the whole file; so the caller must be
// prepared to receive MORE than it asked for, and stop reading when it found
// what it wanted.
char *net_download_span(const char *url, int seconds, long ini, long end_pos,
                         long *size);

// The same, saying WHY it failed (#92). `*status` receives the HTTP code of the
// final response, after the redirects (0 = no response), and `*erro` the
// libcurl code (28 = deadline, 7 = connection refused; 0 on Tizen, which has no
// libcurl). The body only comes back on 2xx: a 403/429/416 is NULL as before,
// but the caller knows how to tell "the CDN refused this connection" from "the
// network went down" — mkvass treats one as a brake and the other as a passing
// failure.
// `final` (optional, `sizeFinal` bytes) receives the address after the
// redirects — the same one net_url_final would give, without an extra request.
// Any pointer may be NULL.
//
// CUT BODY (#92): a 206 that closes before the end (curl 18) is no longer a
// failure — what came stays and the rest is requested from the next byte, until
// complete or a chunk brings nothing (then NULL, with the code). The host that
// cuts gets a request ceiling remembered for the whole session
// (net_cut_host), and the following stretches already go out in chunks of
// that size. `segundos` is the deadline of the WHOLE stretch, not of each
// chunk. net_download_span goes through the same loop.
char *net_download_span_st(const char *url, int seconds, long ini, long end_pos,
                            long *size, int *status, int *error,
                            char *final, unsigned sizeFinal);

// Request ceiling learned for the host of `url` (scheme, host and port), in
// bytes; 0 = the host never cut a Range in this session. A host that cuts is
// also the candidate to drop extra connections: mkvass moves to just one.
long net_cut_host(const char *url);

// 1 when the LAST net_download_span_st OF THIS THREAD failed because a
// following chunk (the rest, after a cut or a ceiling-sized chunk) came back
// with zero bytes and without exceeding the deadline: the server refused to
// continue (#92, v1.4.7: Real-Debrid, with the video playing). Read right after
// the call, on the same thread.
int net_rest_refused(void);

// Byte ceiling of the current transfer (0 = no ceiling). It is internal to the
// module; it is only exposed because net_download_span uses it. Do not touch
// from outside.
#if defined(__GNUC__)
extern _Thread_local long net_ceiling;
#else
extern long net_ceiling;
#endif

// Follows the redirects and returns the FINAL address, without downloading the
// body. It serves to know whether a debrid link leads to the file or to a
// notice video ("downloading.mp4", "slate.mp4") — which PLAYS NORMALLY and so
// raises no error at all. 1 if it managed to resolve.
int net_url_final(const char *url, int seconds, char *dst, unsigned size);

// The same, giving up within a second of `*cancelled` becoming 1. NULL = never.
int net_url_final_cancel(const char *url, int seconds, char *dst, unsigned size,
                         volatile int *cancelled);

// POST of JSON. It exists for Trakt, which only accepts writes by POST.
char *net_post(const char *url, int seconds, const char *const *headers,
                  const char *body_text);

// Same, but returns the HTTP CODE in *status (0 when the request did not even
// go out). It exists because of Supabase: there 401 is not a failure, it is the
// instruction to renew the token and repeat. Without the code at hand, "expired
// session" and "server down" arrive identical — as NULL — and the app either
// loses the session for nothing or enters a retry loop against an error that
// does not go away.
// The error body also comes back: PostgREST explains in the body which function
// or table does not exist, and that string is what distinguishes "old server"
// from "wrong parameter".
// DELETE with a response body (which is usually empty: 204). Returns NULL only
// on TRANSPORT failure; a 4xx comes back with the body and the status in
// `*status`, as in net_post_st. It exists because Trakt removes an item from
// the resume bar by DELETE /sync/playback/:id and answers 404 to the same path
// in POST.
char *net_erase(const char *url, int seconds, const char *const *headers,
                  int *status);
char *net_post_st(const char *url, int seconds, const char *const *headers,
                     const char *body_text, int *status);

// GET with headers AND HTTP code. For the same reason as the POST above: the
// Supabase table read needs to distinguish "table does not exist" (404 with
// PGRST205 in the body) from "no network", because the first means falling back
// to the next table and the second means touching nothing.
//
// WARNING: unlike net_download_with, this does NOT turn 4xx into NULL. The error
// body is precisely what the caller wants to read.
char *net_download_st(const char *url, int seconds, const char *const *headers,
                     int *status);

// The same, of at most `max` bytes, and `final` gets the address after the redirects.
char *net_download_page(const char *url, int seconds, const char *const *headers, long max,
                        int *status, char *final, unsigned sizeFinal);

// GET with per-request measurement. It shares no ceiling, state or accumulators
// with other requests; the diagnostic probe can call this in series or on
// different threads without mixing the numbers.
char *net_download_measured(const char *url, int seconds,
                         const char *const *headers, NetMeasure *measure);
char *net_download_measured_control(const char *url, int seconds,
                                  const char *const *headers,
                                  const NetControl *control,
                                  NetMeasure *measure);
char *net_download_bin_measured_control(const char *url, int seconds,
                                      const char *const *headers,
                                      const NetControl *control,
                                      long *size, NetMeasure *measure);

// The same, and also COPIES THE RESPONSE'S ETag into `etag` (empty when the
// server sent none).
//
// WHY IT IS ONE MORE FUNCTION. No other path in this app needed to read a
// RESPONSE header — status was enough. The recommendations service polls once
// a minute with the app open, and without an ETag every poll would bring the
// whole list back just to find out that nothing changed. With it the common
// case is a 304 without a body: the `etag` returned here is what goes back in
// the `If-None-Match` of the next request, and the value's content is OPAQUE to
// the client — it only hands back what it received.
//
// On a 304 the body is NULL and `*status` is 304; telling that apart from a
// transport failure (`*status` == 0) is up to the caller.
// ONE Range request (`faixa` like "bytes=0-65535" or "bytes=-65536") that also
// reports the file's TOTAL size from the Content-Range header in *total (-1
// when the server did not say). Only a 206 counts: NULL otherwise. Used for
// the OpenSubtitles movie hash (osdbhash.c).
char *net_download_track_total(const char *url, int seconds, const char *const *cab,
                              const char *track, long *size, long long *total);

char *net_download_etag(const char *url, int seconds,
                       const char *const *headers, int *status,
                       char *etag, unsigned sizeEtag);

// THROUGHPUT OF A STREAM: downloads `url` from byte `inicio` for up to
// `segundos` (counted from the FIRST BYTE of the body, not from the connection)
// or `maxBytes`, and THROWS THE BYTES AWAY — nothing is accumulated in memory,
// which is what the TV does not have. It exists for the diagnostic speed test
// (throughput.h).
//
// `kbpsBySecond` receives one sample per WHOLE SECOND of body (up to `nMax`);
// a second in which nothing arrived counts as 0, and that is precisely the bad
// stretch that the "optimal" calculation needs to see. A measurement shorter
// than 1 s (the file ended) becomes a single sample. Returns how many samples
// it wrote.
//
// `cabecalhos` as in net_download_with (the addon's proxyHeaders); `final`
// (optional) receives the address after the redirects. `cancelado` is read
// while receiving.
//
// ON TIZEN there is no way to count bytes while they arrive (synchronous XHR
// delivers the whole body at once): there it is Range requests in growing
// chunks, each one discarded in the JavaScript itself and timed, and each chunk
// becomes as many samples as seconds it took. A CDN without CORS for the app's
// origin (debrid) shows up as status 0 and error -1: the caller says "could not
// measure through the browser", without inventing a number.
typedef struct {
  int status;               // HTTP of the final response; 0 = no response
  int error;                 // libcurl (0 = ok); -1 on Tizen: the browser refused
  long long bytes;          // recebidos (e descartados)
  unsigned long ms;         // from the first byte to the end of the measurement
  unsigned long waitMs;   // from the request to the first byte
  int cancelled;
} NetThroughput;
int net_measure_throughput(const char *url, const char *const *headers, int seconds,
                     long start, long long maxBytes, volatile int *cancelled,
                     int *kbpsBySecond, int nMax, NetThroughput *res,
                     char *final, unsigned sizeFinal);

// A LONG DOWNLOAD, HANDED ON AS IT COMES: `url` from byte `from` up to `to` (0 = the end
// of the file), piece by piece into `take`, on the calling thread. `take` may take its time,
// and that is the brake: while it waits nothing more is asked of the server. It returns 0 to
// stop. `stop` is asked about once a second, also when nothing comes. There is no deadline;
// a server that sends nothing for `stallMs` is given up on. For the film player (film_src.h).
//
// Returns 1 when everything asked for has come. A server that does not know byte ranges
// (it answers 200 to a `from` above 0) counts as a failure, with status 200.
// `res` is filled in before the first bytes reach `take`, so that it knows the size.
typedef struct {
  int status;               // HTTP of the final response; 0 = no response
  int error;                // libcurl (0 = ok)
  long long total;          // size of the whole file, -1 = not said
  long long bytes;          // that came
  char type[64];            // what the server calls it, "" = it doesn't say
} NetStream;
int net_stream(const char *url, const char *const *headers, long long from, long long to,
               unsigned long stallMs, int (*take)(void *u, const char *data, size_t n),
               int (*stop)(void *u), void *u, NetStream *res, char *final, unsigned sizeFinal);

// WHO IS AT THE OTHER END. Every https server has to show a certificate for its name from
// somebody on the app's own list (art/net/roots.pem; the TV's is from the factory). One that
// can't is refused before anything of the request is sent: logins go along with many of them.
// What keeps the app alive when it is the TV that is wrong, and not the servers:
//   NET_CHECK_NO_LIST  the list is missing or can't be read: not checked
//   NET_CHECK_CLOCK    the TV's clock is behind this version of the app: not checked until it is right
//   NET_CHECK_CANT     on this TV no server has ever passed and several in a row did not: not
//                      checked until the next start. Once one has passed (net_check_proven) that
//                      way is closed, or whoever sits in between could use it.
// Until net_check_start() nothing is checked (the tests).
enum { NET_CHECK_ON, NET_CHECK_OFF, NET_CHECK_NO_LIST, NET_CHECK_CLOCK, NET_CHECK_CANT };
void net_check_start(const char *roots, int proven);
void net_check(int on);              // the person's choice
int  net_check_state(void);          // one of the above
int  net_check_proven(void);
enum { NET_WHY_EXPIRED = 1, NET_WHY_EARLY, NET_WHY_NAME, NET_WHY_ISSUER, NET_WHY_SELF, NET_WHY_OTHER };
typedef struct { char host[96], from[96]; int why, allowed; } NetServer;   // from: who led there, often itself; why 0: allowed, and not seen yet
int  net_servers(NetServer *out, int max);           // refused or allowed, any thread
unsigned net_servers_version(void);                  // another number when one of these changed
void net_server_allow(const char *host, int yes);    // from now on without a check
int  net_refused(const char *url);                   // why the server of `url` is refused now, 0 = it is not

// THROUGH ANOTHER COUNTRY: from here on the requests OF THIS THREAD go through the HTTPS proxy
// `v`, until net_via(NULL). Everybody else's keep the normal connection. Only the address's
// host is told to the proxy; what is asked there stays between us and that host (on https).
// The proxy gets a login, so unlike everything else here its certificate IS checked, against
// `roots` (a file of the app's own: the TV's list is from the factory). See nord.h.
typedef struct { char host[96], user[96], word[96], roots[512]; int port; } NetVia;
void net_via(const NetVia *v);
int  net_via_status(void);            // what the proxy answered last on this thread: 200, 407; 0 = nothing
// EVERYTHING ANOTHER WAY (nord_all in nord.h). From net_all() on every request of every thread
// asks `give` for its proxy. 0 = there is none now, and then nothing is sent: never the
// straight way instead. `heard` learns how it went, on the same thread: 1 = the proxy let us
// through, 0 = it did not answer, -1 = it does not take the login. What stays straight: this
// machine, servers at home (192.168..., asked first where they lead to), a thread that has a
// net_via() of its own, and net_straight(1), which is for asking Nord which servers it has.
typedef struct { int (*give)(NetVia *v); void (*heard)(int how); } NetAll;
void net_all(const NetAll *a);        // NULL = off. `a` has to stay
void net_straight(int on);            // this thread
int  net_is_home(const char *url);    // 2 = this machine, 1 = a server at home, 0 = out in the world

// Any request at all, for the plugins (live_relay.h). `method` GET, POST, PUT or DELETE. The
// answer with its headers, a line each; free both. At most `max` bytes of it.
typedef struct { int status, error, cut; char *headers, *body; size_t n; char final[4096]; } NetAnswer;
int  net_ask(const char *method, const char *url, int seconds, const char *const *headers, const char *body, size_t nBody, size_t max, NetAnswer *a);

int  net_via_able(char *what, unsigned size);   // 1 = this TV's libcurl can do it; `what`: its version, for the log

// Registers who LISTENS for 401s. Without this an expired session token was
// just a line in the log — Trakt stayed "connected" on screen while every
// response came back 401. The callback receives the URL and decides whether
// the refusal is its own.
void net_notify_401(void (*f)(const char *url));

// Loads libcurl NOW, on the calling thread. It exists so startup does this on
// the main thread, before any network thread is born: `curl_global_init` is not
// safe between threads, and the internal lock is the second line of defense,
// not the first. Calling more than once costs nothing.
void net_prepare(void);

// THE LAST LINE OF THE APP, in place of `return 0` in main: ends the process at
// once, with what was printed already in the log. Coming back from main runs
// exit(), and OpenSSL cleans itself up there while the network threads, which
// nobody waits for, are still using it: one that opened a connection in that
// instant crashed the app on its way out (tests/net_leave.c). Everything worth
// keeping has to be on disk before this.
void net_leave(void);

// LOG-SAFE URL: only the scheme and the host, with the path cut off.
//
// WHY THIS EXISTS, and it is not paranoia. The debrid key travels in the PATH
// of addon URLs ("https://host/manifest/<id>/<jwt>", "https://host/d/<key>/
// file.mkv"), and the app PRINTS those URLs in several places — right here, and
// in debrid.c. The destination of that text is no longer just a development
// file:
//   - on webOS it goes to /tmp/nuvio.log, which is readable by any process;
//   - on Tizen it goes to the browser console and, with NUVIO_LOG_URL on, leaves
//     the device over the network;
//   - and now it appears ON THE TV SCREEN through the red key panel.
// The panel cuts the URL on display, but cutting only on display protects the
// room and not the file. Cutting at the SOURCE protects both, and the host —
// which is what matters for diagnosing which addon answered — stays in the log.
//
// Writes into `dst` and returns `dst`, so it can go straight into a printf.
// Text without "://" is copied as is (it is not a URL, there is no path to
// hide).
const char *net_url_public(const char *url, char *dst, unsigned size);

#endif
