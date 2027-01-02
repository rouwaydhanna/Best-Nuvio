#include "notices.h"
#include "alerts.h"
#include "crash.h"
#include "island.h"
#include "backup.h"
#include "devmode.h"
#include "trusted.h"
#include "nord_down.h"
#include "data.h"
#include "net.h"
#include "js.h"
#include "gfx.h"
#include "buttons.h"
#include "text.h"
#include "anim.h"
#include "layout.h"
#include "lang.h"
#include "settings.h"
#include "recommend.h"
#include "update.h"
#include "saved_intro.h"
#include "log.h"
#include <math.h>
#include "schedule.h"
#include "dropped.h"
#include "arrival.h"
#include "session.h"
#include "trakt.h"
#include "milestone.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <strings.h>
#include <time.h>

#ifndef NV_VERSION
#define NV_VERSION "dev"
#endif
#ifndef NV_REC_URL
#define NV_REC_URL ""
#endif

// The owner's channel: a file in the repository itself. No new server and no
// secret: anyone can read it, and that is the intent of a notice.
// -DAV_CANAL_HOST=<host>:<port> at compile time points to another channel
// (http://<host>/avisos.json): this is how a notice is previewed before
// publishing it to everyone — preview on the Mac or on the owner's TV. Host and
// not URL because the whole URL does not cross the docker of tools/arm.sh (the
// quotes do not arrive) and a "//" in a -D becomes a comment for the
// preprocessor.
#define NV_STR2(x) #x
#define NV_STR(x) NV_STR2(x)
#ifdef AV_CHANNEL_HOST
#define AV_CHANNEL_URL "http://" NV_STR(AV_CHANNEL_HOST) "/avisos.json"
#else
#define AV_CHANNEL_URL "https://raw.githubusercontent.com/rouwaydhanna/Best-Nuvio/main/avisos.json"
#endif
#define AV_CHANNEL_INTERVAL_MS (30u * 60u * 1000u)
#define AV_MAX        40
#define AV_WATCHED_FILE "avisos-vistos.txt"
#define AV_BRAND_FILE  "sessao-viva.txt"
#define AV_LOG_PREV "/tmp/nuvio-anterior.log"
#define AV_LOG_MAX (200 * 1024)
// 20 s, not 6 (owner, 20/09/2026: "it should stay longer"). Someone looking at a
// card on the other side of the screen takes a while to notice the corner.
#define AV_TOAST_MS   20000.0f


static Notice items[AV_MAX];
static int   n;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;

// Ids already seen, one per line in avisos-vistos.txt. An id that has been seen
// does not trigger a toast again — this is what keeps the owner's notice from
// appearing at every startup during the two weeks it is live.
static char watched2[120][72];
static int  nWatched, watchedRead;

// Painel e toast.
static int   is_open, focus;
static float entry, rol;
static float toastUntil;          // SDL_GetTicks at which the toast disappears; 0 = no toast
static int   toastN;
static float toastA;
static int   watchedDirty;

// Acoes entregues a app.c.
static char askedOpen[24];
static int  askedCode, askedPlay;

// Crash from the previous session and sending the log.
static int   crashDetected;
int notices_crash_detected(void) { return crashDetected; }
static char  crashWhen[40];
#ifdef __EMSCRIPTEN__
// THE PREVIOUS SESSION'S LOG ON TIZEN. There is no file: tools/tizen-shell.html
// stores the Module.print lines in localStorage (nv-log) and, on the next
// startup, rotates it to nv-log-anterior. It is read HERE, on the main thread
// (the only one with localStorage), in notices_start; sendLog runs in a
// pthread and can only use what is already in memory. Up to 1.3.3 the Samsung
// crash arrived with 0 bytes of text — the 5 from #72 said nothing.
static char *logPrev;
#include <emscripten.h>
static void readLogPrev(void) {
  char *js = (char *)EM_ASM_PTR({
    try {
      var t = localStorage.getItem('nv-log-anterior') || '';
      if (t.length > $0) t = t.slice(t.length - $0);
      // TextEncoder and not stringToUTF8: the runtime helpers are not
      // exported in this build (only PThread), and with ASSERTIONS calling one
      // of them aborts.
      var b = new TextEncoder().encode(t);
      var p = _malloc(b.length + 1);
      if (!p) return 0;
      HEAPU8.set(b, p);
      HEAPU8[p + b.length] = 0;
      return p;
    } catch (e) { return 0; }
  }, AV_LOG_MAX);
  logPrev = js;
  if (logPrev && !logPrev[0]) { free(logPrev); logPrev = NULL; }
  printf("[notices] previous session log: %u bytes\n",
         logPrev ? (unsigned)strlen(logPrev) : 0u);
}
#endif
static int   sendState;       // 0 nothing, 1 sending, 2 ok, 3 failed
static pthread_t threadSend;

// THE CRASH CARD, on reopening: one question, two buttons. Opens once
// per crash (the mark is the item id, saved in vistos on close) when the
// home is up and no other card is in front, like schedule_notice.c.
static int   card;            // 1 = aberto
static int   cardFocus;        // 0 = Send, 1 = Not now
static float cardA;
static int   cardPending;    // there's an unasked crash this session
static char  cardId[72];

// Canal do dono.
static pthread_t threadChannel;
static int   channelLive;
static Uint32 channelNext;
static char  channelEtag[80];

// --- vistos ---------------------------------------------------------------------
static void watchedRead2(void) {
  char *t, *p;
  if (watchedRead) return;
  watchedRead = 1;
  t = data_read(AV_WATCHED_FILE);
  if (!t) return;
  p = t;
  while (*p && nWatched < 120) {
    char *end_pos = strchr(p, '\n');
    size_t len = end_pos ? (size_t)(end_pos - p) : strlen(p);
    if (len > 0 && len < sizeof watched2[0]) { memcpy(watched2[nWatched], p, len); watched2[nWatched][len] = 0; nWatched++; }
    if (!end_pos) break;
    p = end_pos + 1;
  }
  free(t);
}
static int wasWatched(const char *id) {
  int i;
  for (i = 0; i < nWatched; i++) if (!strcmp(watched2[i], id)) return 1;
  return 0;
}
static void markWatched(const char *id) {
  if (wasWatched(id)) return;
  if (nWatched >= 120) { memmove(watched2[0], watched2[1], sizeof watched2[0] * 119); nWatched = 119; }
  snprintf(watched2[nWatched++], sizeof watched2[0], "%s", id);
  watchedDirty = 1;
}
void notices_reload(void) { pthread_mutex_lock(&lock); nWatched = 0; watchedRead = watchedDirty = 0; watchedRead2(); pthread_mutex_unlock(&lock); }
static void watchedWrite(void) {
  char buf[120 * 72 + 8];
  size_t u = 0;
  int i;
  if (!watchedDirty) return;
  watchedDirty = 0;
  buf[0] = 0;
  for (i = 0; i < nWatched && u + 74 < sizeof buf; i++)
    u += (size_t)snprintf(buf + u, sizeof buf - u, "%s\n", watched2[i]);
  data_write(AV_WATCHED_FILE, buf);
}

// --- items ------------------------------------------------------------------------
// "Not now" in the list out of the clock: that alert does not come back.
static const char *offKey(const char *id) {
  static char k[72];
  snprintf(k, sizeof k, "x:%.69s", id);
  return k;
}
static int dismissed(const char *id) { return wasWatched(offKey(id)); }
// Keeps one item per id, updating title/text when it already exists. Returns 1
// if it is NEW (for the toast).
static int by(const char *id, int kind, const char *title_text, const char *text, const char *target) {
  int i;
  for (i = 0; i < n; i++) if (!strcmp(items[i].id, id)) {
    snprintf(items[i].title_text, sizeof items[i].title_text, "%s", title_text);
    snprintf(items[i].text, sizeof items[i].text, "%s", text);
    return 0;
  }
  if (dismissed(id)) return 0;
  if (n >= AV_MAX) { memmove(&items[0], &items[1], sizeof items[0] * (AV_MAX - 1)); n = AV_MAX - 1; }
  memset(&items[n], 0, sizeof items[n]);
  snprintf(items[n].id, sizeof items[n].id, "%s", id);
  items[n].kind = kind;
  snprintf(items[n].title_text, sizeof items[n].title_text, "%s", title_text);
  snprintf(items[n].text, sizeof items[n].text, "%s", text);
  if (target) snprintf(items[n].target, sizeof items[n].target, "%s", target);
  items[n].watched = wasWatched(id);
  n++;
  return !items[n - 1].watched;
}
static void take_out(const char *id) {
  int i;
  for (i = 0; i < n; i++) if (!strcmp(items[i].id, id)) {
    memmove(&items[i], &items[i + 1], sizeof items[0] * (size_t)(n - i - 1));
    n--; return;
  }
}
// THE TOAST CLOCK STARTS AT THE FIRST FRAME IN WHICH IT CAN BE SEEN, not
// when the notice arrives: the crash one is born at startup, with the profile
// screen in front, and with the clock running from there it had already expired
// by the time the home appeared (measured in the Mac preview: 32 s startup,
// 6 s toast).
static int toastPending;
static float sayFor;              // how long the clock speaks this time (sayIt)
const char *notices_icon(int kind);
// What is said about this TV has one place in the list, and its id changes with the news.
static int about(const char *kind, const char *id, const char *title, const char *text) {
  size_t k = strlen(kind);
  for (int i = n - 1; i >= 0; i--)
    if (!strncmp(items[i].id, kind, k) && (!id || strcmp(items[i].id, id))) {
      char old[72];
      snprintf(old, sizeof old, "%s", items[i].id);
      take_out(old);
    }
  return id ? by(id, AV_TV, title, text, NULL) : 0;
}
static int demoNotice(const char *id, int kind, const char *t, const char *x, const char *target) { return by(id, kind, t, x, target); }
static void toast(int new_ones) {
  if (new_ones <= 0) return;
  toastN += new_ones;
  toastPending = 1;
}

int notices_n_new(void) {
  int i, k = 0;
  for (i = 0; i < n; i++) if (!items[i].watched) k++;
  return k;
}

// --- crash and log ---------------------------------------------------------
// THE MARK HAS TWO LINES. The first ("1.4.1 2026-09-22 18:40") is the usual
// one: existing at the next opening means the session did not go through
// notices_end. The second is the LAST SIGN OF LIFE — window event,
// session seconds and rss — and exists because "did not say goodbye" alone
// separated nothing: 17 logs from 6 people on 1.4.0 and not a single line saying
// whether the TV killed the app in the background (last=hidden), whether it
// crashed in the middle of use (last=alive with high rss) or whether the TV was
// turned off. Report 22b asked for exactly this.
static char brandCab[64];
static char brandSignal[96];
static void brandWrite(int light) {
  char buf[180];
  snprintf(buf, sizeof buf, "%s\n%s\n", brandCab, brandSignal);
  if (light) data_write_light(AV_BRAND_FILE, buf);
  else      data_write(AV_BRAND_FILE, buf);
}
static void brandStore(void) {
  time_t t = time(NULL);
  struct tm tmv;
  localtime_r(&t, &tmv);
  snprintf(brandCab, sizeof brandCab, "%s %04d-%02d-%02d %02d:%02d", NV_VERSION,
           tmv.tm_year + 1900, tmv.tm_mon + 1, tmv.tm_mday, tmv.tm_hour, tmv.tm_min);
  snprintf(brandSignal, sizeof brandSignal, "ultimo=arranque t=0s");
  brandWrite(0);
}
// `evento` NULL = periodic beat: only rewrites every 60 s and through the
// LIGHT write (on Tizen, the IDBFS 15 s clock instead of the 700 ms one). A
// window event writes immediately and through the normal write: it is the signal
// that matters most and the one with the least time to reach the disk before the
// TV kills the process.
void notices_signal(const char *event, float rssMb) {
  static Uint32 ultBeat;
  Uint32 now = SDL_GetTicks();
  if (!brandCab[0]) return;                    // before notices_start
  if (!event) {
    if (ultBeat && now - ultBeat < 60000) return;
    ultBeat = now;
  }
  snprintf(brandSignal, sizeof brandSignal, "ultimo=%s t=%us rss=%.0fMB",
           event ? event : "vivo", (unsigned)(now / 1000), rssMb);
  brandWrite(event == NULL);
}

static int idHead(const char **cab, char *aut, size_t nAut, char *via, size_t nVia, char *key2, size_t nKey) {
  const char *tcab[4];
  if (trakt_active() && trakt_headers(tcab, aut, nAut, key2, nKey)) {
    snprintf(via, nVia, "X-Nuvio-Auth: trakt");
  } else if (session_token()[0]) {
    snprintf(aut, nAut, "Authorization: Bearer %s", session_token());
    snprintf(via, nVia, "X-Nuvio-Auth: nuvio");
  } else return 0;
  cab[0] = aut; cab[1] = via; cab[2] = "Content-Type: application/json"; cab[3] = NULL;
  return 1;
}

static void jsonEsc(char *dst, size_t size, const char *s) {
  size_t u = 0;
  for (; *s && u + 7 < size; s++) {
    unsigned char c = (unsigned char)*s;
    if (c == '"' || c == '\\') { dst[u++] = '\\'; dst[u++] = (char)c; }
    else if (c == '\n') { dst[u++] = '\\'; dst[u++] = 'n'; }
    else if (c == '\r') continue;
    else if (c < 0x20) { u += (size_t)snprintf(dst + u, size - u, "\\u%04x", c); }
    else dst[u++] = (char)c;
  }
  dst[u] = 0;
}

static int extractLogId(const char *json, char *dst, unsigned size) {
  const char *p, *q;
  size_t n;
  if (!dst || size < 2) return 0;
  dst[0] = 0;
  if (!json) return 0;
  p = strstr(json, "registro_id");
  if (!p) p = strstr(json, "registroId");
  if (!p) p = strstr(json, "\\\"id\\\"");
  if (!p) return 0;
  p = strchr(p, ':');
  if (!p) return 0;
  p++;
  while (*p == ' ' || *p == '\t' || *p == '"') p++;
  q = p;
  while (*q && *q != '"' && *q != ',' && *q != '}' &&
         (unsigned char)*q > 0x20) q++;
  n = (size_t)(q - p);
  if (!n || n >= size) return 0;
  // `"log_id": null` is NOT a receipt: it is the Worker saying it did not
  // save. Without this the "null" was copied as the id and the diagnostics showed
  // "sent".
  if (n == 4 && !strncmp(p, "null", 4)) return 0;
  memcpy(dst, p, n);
  dst[n] = 0;
  return 1;
}

int notices_send_diagnostics(const char *exec_id, const char *report,
                              char *log_id, unsigned size_log_id) {
  char aut[2200], via[40], key2[160], *esc = NULL, *body_text = NULL, *resp = NULL;
  const char *cab[5];
  char url[300];
  int status = 0, ok = 0;
  size_t n;
  if (log_id && size_log_id) log_id[0] = 0;
  if (!exec_id || !*exec_id || !report || !NV_REC_URL[0]) return 0;
  if (!idHead(cab, aut, sizeof aut, via, sizeof via, key2, sizeof key2)) return 0;
  n = strlen(report);
  esc = malloc(n * 2 + 8);
  body_text = malloc(n * 2 + 640);
  if (!esc || !body_text) goto end_pos;
  jsonEsc(esc, n * 2 + 8, report);
  snprintf(body_text, n * 2 + 640,
           "{\"versao\":\"%s\",\"plataforma\":\"%s\",\"execucao_id\":\"%s\",\"texto\":\"%s\"}",
           NV_VERSION,
#ifdef __EMSCRIPTEN__
           "tizen",
#elif defined(__ANDROID__)
           "androidtv",
#elif defined(__APPLE__)
           "mac",
#else
           "webos",
#endif
           exec_id, esc);
  snprintf(url, sizeof url, "%s/v1/registro", NV_REC_URL);
  resp = net_post_st(url, 30, cab, body_text, &status);
  if (status >= 200 && status < 300 && resp &&
      extractLogId(resp, log_id, size_log_id)) ok = 1;
  printf("[diagnostics] send %s: HTTP %d%s\n", ok ? "confirmed" : "failed", status,
         ok ? "" : " (no receipt from this run)");
  fflush(stdout);
end_pos:
  free(resp);
  free(body_text);
  free(esc);
  return ok;
}

// MANUAL SEND, from Settings (owner, 20/09/2026): the same path as the crash,
// with THIS session's log. `u` == &ATUAL chooses the source. On Tizen the
// current log is read from localStorage on the main thread before the send
// thread is born (notices_send_log_current); on LG the file is the usual one.
static const int CURRENT = 1;
// AUTOMATIC SEND (setting "Enviar registros sozinho", 20/09/2026): the same
// two sends, without a button. They do not touch sendState when they finish, so
// the "Enviar registro" line in Settings does not say "sent" for something the
// person did not press.
static const int AUTO_CURRENT = 2, AUTO_PREV = 3;
static const char *nowText(void) {
  static char buf[40];
  time_t t = time(NULL);
  struct tm tmv;
  localtime_r(&t, &tmv);
  snprintf(buf, sizeof buf, "%04d-%02d-%02d %02d:%02d (manual)", tmv.tm_year + 1900, tmv.tm_mon + 1,
           tmv.tm_mday, tmv.tm_hour, tmv.tm_min);
  return buf;
}
static const char *nowTextAuto(const char *brand) {
  static char buf[48];
  time_t t = time(NULL);
  struct tm tmv;
#ifdef _WIN32
  localtime_s(&tmv, &t);
#else
  localtime_r(&t, &tmv);
#endif
  snprintf(buf, sizeof buf, "%04d-%02d-%02d %02d:%02d (%s)", tmv.tm_year + 1900,
           tmv.tm_mon + 1, tmv.tm_mday, tmv.tm_hour, tmv.tm_min, brand);
  return buf;
}
#ifdef __EMSCRIPTEN__
static char *logCurrent;
#endif
// --- SEND LOG WITHOUT A SERVER (this fork has no NV_REC_URL) ---------------
// Roro chose (09/12/2026): the logs go to an unlisted dpaste.com page that
// expires after one day, and the TV shows its link. What goes: the previous
// session's log and this one's (100 KB tail of each), with secrets removed
// first: JWTs, any token-like run of 28+ letters/digits, key=/token=/password=
// values and e-mail addresses.
static char sendLink[96];
const char *notices_send_link(void) { return sendLink; }
#ifndef __EMSCRIPTEN__
static int ehTok(int c) { return isalnum(c) || c == '_' || c == '-'; }
static size_t clear(const char *in, char *out, size_t cap) {
  size_t o = 0;
  const char *p = in;
  static const char *const KEYS[] = { "key=", "token=", "apikey=", "api_key=", "password=",
                                        "senha=", "secret=", "auth=", "code=", "refresh=" };
  while (*p && o + 16 < cap) {
    size_t k, run;
    // key=value
    for (k = 0; k < sizeof KEYS / sizeof *KEYS; k++) {
      size_t l = strlen(KEYS[k]);
      if (!strncasecmp(p, KEYS[k], l)) {
        memcpy(out + o, p, l); o += l; p += l;
        while (*p && !strchr("&\" \n\t,;}", *p)) p++;
        memcpy(out + o, "[x]", 3); o += 3;
        break;
      }
    }
    if (k < sizeof KEYS / sizeof *KEYS) continue;
    // e-mail
    if (*p == '@' && o > 0 && ehTok((unsigned char)out[o - 1])) {
      const char *q = p + 1;
      while (ehTok((unsigned char)*q) || *q == '.') q++;
      if (q > p + 3 && memchr(p, '.', (size_t)(q - p))) {
        while (o > 0 && (ehTok((unsigned char)out[o - 1]) || out[o - 1] == '.')) o--;
        memcpy(out + o, "[email]", 7); o += 7; p = q; continue;
      }
    }
    // long token-like runs (JWT parts, API keys, debrid tokens)
    if (ehTok((unsigned char)*p) && (p == in || !ehTok((unsigned char)p[-1]))) {
      for (run = 0; ehTok((unsigned char)p[run]) || (p[run] == '.' && ehTok((unsigned char)p[run + 1])); run++) ;
      if (run >= 28 || !strncmp(p, "eyJ", 3)) {
        if (run >= 16 || !strncmp(p, "eyJ", 3)) { memcpy(out + o, "[redacted]", 10); o += 10; p += run; continue; }
      }
      memcpy(out + o, p, run); o += run; p += run; continue;
    }
    out[o++] = *p++;
  }
  out[o] = 0;
  return o;
}
static char *readTail(const char *fpath, long max, size_t *n) {
  FILE *f = fpath ? fopen(fpath, "rb") : NULL;
  char *t;
  long size;
  *n = 0;
  if (!f) return NULL;
  fseek(f, 0, SEEK_END); size = ftell(f);
  if (size > max) fseek(f, size - max, SEEK_SET); else rewind(f);
  t = malloc((size_t)max + 1);
  if (t) { *n = fread(t, 1, (size_t)max, f); t[*n] = 0; }
  fclose(f);
  return t;
}
static void *sendPaste(void) {
  size_t n1 = 0, n2 = 0, nb, i, o = 0;
  char *ant = readTail(AV_LOG_PREV, 100 * 1024, &n1);
  char *atu = readTail(log_file(), 100 * 1024, &n2);
  char *raw = malloc(n1 + n2 + 512), *clean, *body_text, *resp;
  int status = 0;
  static const char *const cab[] = { "Content-Type: application/x-www-form-urlencoded",
                                     "User-Agent: BestNuvio-log/1.0", NULL };
  if (!raw) { free(ant); free(atu); sendState = 3; return NULL; }
  nb = (size_t)snprintf(raw, 512, "Roroflix %s log\n\n===== PREVIOUS SESSION =====\n", NV_VERSION);
  if (ant) { memcpy(raw + nb, ant, n1); nb += n1; }
  nb += (size_t)sprintf(raw + nb, "\n\n===== THIS SESSION =====\n");
  if (atu) { memcpy(raw + nb, atu, n2); nb += n2; }
  raw[nb] = 0;
  free(ant); free(atu);
  clean = malloc(nb * 2 + 64);
  body_text = clean ? malloc(nb * 6 + 128) : NULL;
  if (!body_text) { free(raw); free(clean); sendState = 3; return NULL; }
  nb = clear(raw, clean, nb * 2 + 64);
  free(raw);
  o = (size_t)sprintf(body_text, "expiry_days=1&syntax=text&content=");
  for (i = 0; i < nb; i++) {
    unsigned char c = (unsigned char)clean[i];
    if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') body_text[o++] = (char)c;
    else { sprintf(body_text + o, "%%%02X", c); o += 3; }
  }
  body_text[o] = 0;
  free(clean);
  resp = net_post_st("https://dpaste.com/api/v2/", 40, cab, body_text, &status);
  free(body_text);
  sendLink[0] = 0;
  if (resp && status >= 200 && status < 300) {
    const char *h = strstr(resp, "https://");
    if (h) {
      size_t l = strcspn(h, " \r\n\"");
      if (l >= sizeof sendLink) l = sizeof sendLink - 1;
      memcpy(sendLink, h + 8, l > 8 ? l - 8 : 0); sendLink[l > 8 ? l - 8 : 0] = 0;   // without https://
    }
  }
  printf("[notices] log on dpaste: HTTP %d %s\n", status, sendLink[0] ? sendLink : "(no link)");
  fflush(stdout);
  free(resp);
  sendState = sendLink[0] ? 2 : 3;
  return NULL;
}
#endif

static void *sendLog(void *u) {
  static char aut[2200], via[40], key2[160];
  const char *cab[5];
  char *text = NULL, *body_text, *resp;
  size_t nText = 0;
  int status = 0;
  int manual = (u == &CURRENT || u == &AUTO_CURRENT);
  int auto_ = (u == &AUTO_CURRENT || u == &AUTO_PREV);
#ifndef __EMSCRIPTEN__
  if (!NV_REC_URL[0]) return auto_ ? (sendState = 0, NULL) : sendPaste();
#endif
#ifdef __EMSCRIPTEN__
  { const char *source2 = manual ? logCurrent : logPrev;
    if (source2) { text = strdup(source2); if (text) nText = strlen(text); } }
#else
  { const char *fpath = manual ? log_file() : AV_LOG_PREV;
    FILE *f = fpath ? fopen(fpath, "rb") : NULL;
    if (f) {
      long size;
      fseek(f, 0, SEEK_END); size = ftell(f);
      if (size > AV_LOG_MAX) fseek(f, size - AV_LOG_MAX, SEEK_SET); else rewind(f);
      text = malloc(AV_LOG_MAX + 1);
      if (text) { nText = fread(text, 1, AV_LOG_MAX, f); text[nText] = 0; }
      fclose(f);
    } }
#endif
  if (!idHead(cab, aut, sizeof aut, via, sizeof via, key2, sizeof key2)) {
    free(text); sendState = 3; return NULL;
  }
  body_text = malloc(nText * 2 + 512);
  if (!body_text) { free(text); sendState = 3; return NULL; }
  { char *esc = malloc(nText * 2 + 8);
    if (!esc) { free(body_text); free(text); sendState = 3; return NULL; }
    jsonEsc(esc, nText * 2 + 8, text ? text : "");
    snprintf(body_text, nText * 2 + 512,
             "{\"versao\":\"%s\",\"plataforma\":\"%s\",\"quando\":\"%s\",\"texto\":\"%s\"}",
             NV_VERSION,
#ifdef __EMSCRIPTEN__
             "tizen",
#elif defined(__ANDROID__)
             "androidtv",
#elif defined(__APPLE__)
             "mac",
#else
             "webos",
#endif
             u == &AUTO_CURRENT ? nowTextAuto("auto") :
             u == &AUTO_PREV ? nowTextAuto("anterior") :
             manual ? nowText() : crashWhen, esc);
    free(esc); }
  free(text);
  { char url[300];
    snprintf(url, sizeof url, "%s/v1/registro", NV_REC_URL);
    resp = net_post_st(url, 30, cab, body_text, &status); }
  free(body_text);
  free(resp);
  sendState = auto_ ? 0 : (status >= 200 && status < 300) ? 2 : 3;
  printf("[notices] log sent%s: HTTP %d\n", auto_ ? " (alone)" : "", status);
  fflush(stdout);
  return NULL;
}

// --- canal do dono ------------------------------------------------------------
static int versionBigger(const char *a, const char *b) {   // a > b ?
  int ma = 0, in = 0, pa = 0, mb = 0, nb = 0, pb = 0;
  sscanf(a, "%d.%d.%d", &ma, &in, &pa);
  sscanf(b, "%d.%d.%d", &mb, &nb, &pb);
  if (ma != mb) return ma > mb;
  if (in != nb) return in > nb;
  return pa > pb;
}
static void todayIso(char *dst, size_t size) {
  time_t t = time(NULL);
  struct tm tmv;
  localtime_r(&t, &tmv);
  snprintf(dst, size, "%04d-%02d-%02d", tmv.tm_year + 1900, tmv.tm_mon + 1, tmv.tm_mday);
}
static void *threadChannelFn(void *u) {
  const char *cab[3];
  char cabEtag[100];
  char *body_text;
  (void)u;
  cab[0] = NULL;
  if (channelEtag[0]) { snprintf(cabEtag, sizeof cabEtag, "If-None-Match: %s", channelEtag); cab[0] = cabEtag; cab[1] = NULL; }
  body_text = net_download_with(AV_CHANNEL_URL, 15, cab);
  if (body_text && strchr(body_text, '[')) {
    const char *p = js_root_array(body_text);
    char today[12];
    int new_ones = 0;
    todayIso(today, sizeof today);
    pthread_mutex_lock(&lock);
    while (p) {
      const char *f = js_end(p);
      char id[72] = "", since[12] = "", until[12] = "", plat[12] = "", untilV[16] = "";
      char ttl[160] = "", titleEn[160] = "", txt[420] = "", txtEn[420] = "";
      int english = settings_lang_english(), ok = 1;
      js_text(p, f, "id", id, sizeof id);
      js_text(p, f, "desde", since, sizeof since);
      js_text(p, f, "ate", until, sizeof until);
      js_text(p, f, "plataforma", plat, sizeof plat);
      js_text(p, f, "ate_versao", untilV, sizeof untilV);
      js_text(p, f, "titulo", ttl, sizeof ttl);
      js_text(p, f, "titulo_en", titleEn, sizeof titleEn);
      js_text(p, f, "texto", txt, sizeof txt);
      js_text(p, f, "texto_en", txtEn, sizeof txtEn);
      if (!id[0] || !ttl[0]) ok = 0;
      if (since[0] && strcmp(today, since) < 0) ok = 0;
      if (until[0] && strcmp(today, until) > 0) ok = 0;
      if (untilV[0] && versionBigger(NV_VERSION, untilV)) ok = 0;
#ifdef __EMSCRIPTEN__
      if (plat[0] && strcmp(plat, "todas") && strcmp(plat, "tizen")) ok = 0;
#else
      if (plat[0] && strcmp(plat, "todas") && strcmp(plat, "lg")) ok = 0;
#endif
      { char cid[72];
        snprintf(cid, sizeof cid, "canal:%s", id);
        if (ok) new_ones += by(cid, AV_CHANNEL, english && titleEn[0] ? titleEn : ttl,
                             english && txtEn[0] ? txtEn : txt, NULL);
        else take_out(cid); }
      p = js_next(f);
    }
    pthread_mutex_unlock(&lock);
    toast(new_ones);
    printf("[notices] channel read: %d new notice(s)\n", new_ones);
    fflush(stdout);
  }
  free(body_text);
  channelLive = 0;
  return NULL;
}

// --- ciclo ---------------------------------------------------------------------------
void notices_start(void) {
  char *m;
  watchedRead2();
  m = data_read(AV_BRAND_FILE);
  // A PRESENT MARK IS NOT A CRASH when the previous session said goodbye outside
  // the IDBFS (issue #120; see data_farewell_read). On Tizen the removal of the
  // mark may not reach IndexedDB before the process dies; and the TV closing the
  // hidden app (Home, Exit, power off) is not the app crashing.
  { int desp = data_farewell_read();
    if (m && desp) {
      printf("[notices] previous session marker present, but it said goodbye (%s): not a crash\n",
             desp == 1 ? "exit through the app" : "page hidden, the TV closed in the background");
      fflush(stdout);
      free(m); m = NULL;
    } }
  if (m) {
    char v[24] = "", signal_[96] = "";
    const char *nl;
    // "1.3.1 2026-09-19 18:40" and, since 1.4.1, a second line with the
    // last sign of life (see brandStore). An old mark has no second line.
    sscanf(m, "%23s %39[^\n]", v, crashWhen);
    nl = strchr(m, '\n');
    if (nl && nl[1]) sscanf(nl + 1, "%95[^\n]", signal_);
    crashDetected = 1;
    free(m);
    printf("[notices] the previous session (%s, %s) didn't say goodbye: marker present; %s\n",
           v, crashWhen, signal_[0] ? signal_ : "no last signal (old mark)");
    fflush(stdout);
#ifdef __EMSCRIPTEN__
    readLogPrev();
#endif
    // Only what crashed goes in the list. Where crash.c watches for it, a session that ended
    // without a report was closed by the TV (Back held down, the app list, an update, power).
    if (crash_reported()) { char id[72], ttl[160], txt[420];
      snprintf(id, sizeof id, "crash:%s", crashWhen);
      snprintf(ttl, sizeof ttl, "%s", i18n("The app closed on its own"));
      snprintf(txt, sizeof txt, i18n("At %s Roroflix stopped without warning. If you like, send that session's log to help find the cause."), crashWhen);
      // NO CARD AND NO TOAST AT STARTUP (owner, 23/09/2026: "remove the
      // message about sending the log when entering the app, we already have the
      // logs"). The crash stays only in the Avisos list, silently; whoever turned
      // on automatic sending keeps sending the previous log (notices_send_auto_step).
      pthread_mutex_lock(&lock);
      (void)by(id, AV_CRASH, ttl, txt, NULL);
      pthread_mutex_unlock(&lock); }
  }
  brandStore();
  channelNext = SDL_GetTicks() + 8000;   // after the home, not together with it
  // DEMO: NUVIO_AVISOS_DEMO=1 (2 = with the crash card) puts one item of each type in the list, to
  // look at the panel without waiting for a real friend, premiere, new version or
  // crash. Preview only; the TV has no environment.
  { const char *demo = getenv("NUVIO_AVISOS_DEMO");
    if (demo && (demo[0] == '1' || demo[0] == '2')) {
      int new_ones = 0;
      pthread_mutex_lock(&lock);
      // FAKE DATA, not a label: the texts below imitate what the network
      // would bring (friend name, title, owner notice), so they go through
      // demoNotice and not i18n — the i18n sweep knows this.
      new_ones += demoNotice("demo:rec", AV_REC, i18n("Friend recommendation"),
                   "Gustavo says The Gentlemen is worth every minute. It waits in Saved.", NULL);
      new_ones += demoNotice("demo:agenda", AV_SCHEDULE, i18n("New episode"),
                   "From — S4E9 · The Last Tree", "tt9900004");
      new_ones += demoNotice("demo:streaming", AV_STREAM, i18n("Now streaming"),
                   "Project Hail Mary · now on Prime Video", "tt9900013");
      new_ones += demoNotice("demo:update", AV_UPDATE, i18n("Update available"),
                   "Version 9.9.9 is available. You are on 2.19.0.", "9.9.9");
      new_ones += demoNotice("demo:canal", AV_CHANNEL, "The TV guide is slow",
                   "On this version the guide waits for the network each time it opens. The next one fixes it.", NULL);
      new_ones += demoNotice("demo:crash", AV_CRASH, i18n("The app closed on its own"),
                   "At 18:57 Roroflix stopped without warning. If you like, send that session's log to help find the cause.", NULL);
      pthread_mutex_unlock(&lock);
      toast(new_ones);
      cardPending = demo[0] == '2'; snprintf(cardId, sizeof cardId, "demo:crash");
      if (!crashWhen[0]) snprintf(crashWhen, sizeof crashWhen, "2026-09-19 18:57");
    } }
}

void notices_show_if_any(void) {
  if (!cardPending || card || is_open) return;
  cardPending = 0;
  card = 1; cardFocus = 0;
}
int notices_card_is_open(void) { return card; }

static void cardClose(void) {
  card = 0;
  pthread_mutex_lock(&lock);
  markWatched(cardId);
  { int i; for (i = 0; i < n; i++) if (!strcmp(items[i].id, cardId)) items[i].watched = 1; }
  pthread_mutex_unlock(&lock);
  watchedDirty = 1;
}

static void sendNow(void) {
  if (sendState == 1) return;
  sendState = 1;
  if (pthread_create(&threadSend, NULL, sendLog, NULL) == 0) pthread_detach(threadSend);
  else sendState = 3;
}

static int cardEvent(const SDL_Event *e) {
  SDL_Keycode k = e->key.keysym.sym;
  int sc = e->key.keysym.scancode;
  if (e->type != SDL_KEYDOWN) return 1;
  if (e->key.repeat) return 1;
  if (k == SDLK_LEFT)  { cardFocus = 0; return 1; }
  if (k == SDLK_RIGHT) { cardFocus = 1; return 1; }
  if (k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE || sc == NV_SCANCODE_BACK) { cardClose(); return 1; }
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) {
    if (sendState == 2 || sendState == 3) { cardClose(); return 1; }   // "Fechar" after sending
    if (cardFocus == 0) sendNow();
    else cardClose();
    return 1;
  }
  return 1;
}

// Card button: the TABLE PILL (buttons.h). "Enviar registro" is the
// primary (72 px, filled surface), "Agora nao" the secondary (56 px, outline
// only) — the hierarchy is scale and weight, not a second color. Both
// align by the BASE. `ar/ag/ab` are left over from the old signature; the table
// reads the highlight by itself.
static float button(float x, float y, const char *rot, int focus, float a, float ar, float ag, float ab, int primary) {
  float h = primary ? BUTTON_H_PRIMARY : BUTTON_H_SECONDARY;
  GfxRect r = { x, y + (BUTTON_H_PRIMARY - h), button_width(rot, NULL, primary), h };
  (void)ar; (void)ag; (void)ab;
  button_pill(r, rot, NULL, focus ? 1.0f : 0.0f, primary, 0, a);
  return r.w;
}

static void cardDraw(void) {
  const float W = 980.0f, H = 336.0f;
  float a = cardA, x = (NV_SCREEN_W - W) * 0.5f, y = (NV_SCREEN_H - H) * 0.5f + (1.0f - a) * 30.0f;
  float ar, ag, ab, bx;
  char txt[300];
  if (a < 0.01f) return;
  settings_accent(&ar, &ag, &ab);
  gfx_color((GfxRect){ 0, 0, NV_SCREEN_W, NV_SCREEN_H }, 0.0f, 0, 0, 0, 0.70f * a);
  // Keeps the card's ambient light to give depth without making the action's
  // focus state a saturated block.
  gfx_color((GfxRect){ x, y, W, H }, 28.0f / H, 0.055f, 0.058f, 0.068f, 0.94f * a);
  gfx_light_corner((GfxRect){ x, y, W, H }, 28.0f / H, W * 0.05f, -W * 0.15f, W * 0.5f, ar, ag, ab, 0.22f * a);
  gfx_color((GfxRect){ x + 56.0f, y + 56.0f, 56.0f, 56.0f }, 0.5f, 0.16f, 0.17f, 0.20f, a);
  gfx_icon((GfxRect){ x + 69.0f, y + 69.0f, 30.0f, 30.0f }, "fluxo", 0.62f, 0.80f, 0.96f, a);
  { TxtLine t = txt_line(TXT_TITLE3, i18n("The app closed on its own"), 246, 247, 252, 255);
    txt_draw_alpha(t, x + 136.0f, y + 52.0f, a); }
  snprintf(txt, sizeof txt, i18n("At %s Roroflix stopped without warning. That session's log (the last 200 KB, no passwords or keys) helps find the cause. Send it?"), crashWhen);
  txt_block(TXT_BODY, txt, 200, 203, 210, x + 56.0f, y + 132.0f, W - 112.0f, 34.0f, a, 3);
  bx = x + 56.0f;
  if (sendState == 1) {
    TxtLine t = txt_line(TXT_BODY, i18n("Sending…"), 200, 203, 210, 255);
    txt_draw_alpha(t, bx, y + H - 56.0f - BUTTON_H_PRIMARY + 22.0f, a);
  } else if (sendState == 2 || sendState == 3) {
    static char lk[140];
    if (sendState == 2 && sendLink[0]) snprintf(lk, sizeof lk, i18n("sent: %s"), sendLink);
    TxtLine t = txt_line(TXT_BODY, sendState == 2 ? (sendLink[0] ? lk : i18n("Log sent. Thank you.")) : i18n("Could not send right now."),
                           sendState == 2 ? 120 : 237, sendState == 2 ? 200 : 77, sendState == 2 ? 140 : 77, 255);
    txt_draw_alpha(t, bx, y + H - 56.0f - BUTTON_H_PRIMARY + 22.0f, a);
    button(x + W - 56.0f - button_width(i18n("Close"), NULL, 1), y + H - 56.0f - BUTTON_H_PRIMARY, i18n("Close"), 1, a, ar, ag, ab, 1);
  } else {
    bx += button(bx, y + H - 56.0f - BUTTON_H_PRIMARY, i18n("Send log"), cardFocus == 0, a, ar, ag, ab, 1) + BUTTON_GAP;
    button(bx, y + H - 56.0f - BUTTON_H_PRIMARY, i18n("Not now"), cardFocus == 1, a, ar, ag, ab, 0);
  }
}

void notices_end(void) {
  data_farewell_end();   // on Tizen: synchronous, valid even if the erase below does not reach the disk
  data_erase(AV_BRAND_FILE);
  watchedWrite();
}

// "From · season 4, first episode", "From · season 4, 8 episodes", "From — S4E9 · The Last Tree".
static void episodeWords(const AgDrop *d, char *dst, size_t size) {
  const char *t = d->it->title_text, *name = d->when == d->it->dataNext ? d->it->nameEp : "";
  int n = d->last - d->first + 1;
  char day[48];
  if (d->season <= 0) {
    schedule_when(d->when, day, sizeof day);
    snprintf(dst, size, i18n("%s · out %s"), t, day);
  } else if (d->opens && n > 1) snprintf(dst, size, i18n("%s · season %d, %d episodes"), t, d->season, n);
  else if (d->opens) snprintf(dst, size, i18n("%s · season %d, first episode"), t, d->season);
  else if (n > 1) snprintf(dst, size, i18n("%s · %d new episodes"), t, n);
  else snprintf(dst, size, i18n("%s — S%dE%d%s%s"), t, d->season, d->first, name[0] ? " · " : "", name);
}

// Sources the app already has: one item per state, updated every loop.
static void harvestLocal(void) {
  int new_ones = 0;
  pthread_mutex_lock(&lock);
  // Recomendacoes
  { int k = recommend_active() ? recommend_n_new() : 0;
    if (k > 0) {
      char txt[200];
      snprintf(txt, sizeof txt, k == 1 ? i18n("%d new recommendation from a friend. Open Saved to see it.")
                                       : i18n("%d new recommendations from friends. Open Saved to see them."), k);
      new_ones += by("rec", AV_REC, i18n("Friend recommendation"), txt, NULL);
    } else take_out("rec"); }
  // Atualizacao
  { const char *v = update_new();
    if (v && v[0]) {
      char id[72], txt[200];
      snprintf(id, sizeof id, "update:%s", v);
      snprintf(txt, sizeof txt, i18n("Version %s is available. You are on %s."), v, NV_VERSION);
      new_ones += by(id, AV_UPDATE, i18n("Update available"), txt, v);
    } }
  // What came out of the shows with a reminder (schedule_drops): told when the person was up
  // to date. For somebody behind it goes on the list of what was seen, so that catching up
  // the day after doesn't bring it up late.
  { static AgDrop v[40];
    int q = schedule_drops(v, 40, AG_DROP_DAYS), i;
    for (i = n - 1; i >= 0; i--)          // a show given up on takes its alerts along
      if (items[i].kind == AV_SCHEDULE && dropped_has(items[i].target)) {
        char gone[sizeof items[i].id];
        snprintf(gone, sizeof gone, "%s", items[i].id);
        take_out(gone);
      }
    for (i = 0; i < q; i++) {
      const AgDrop *d = &v[i];
      const AgItem *it = d->it;
      char id[72], old[72], txt[300];
      if (d->season > 0) snprintf(id, sizeof id, "estreia:%s:%d:%d", it->imdb, d->season, d->first);
      else snprintf(id, sizeof id, "estreia:%s:%s", it->imdb, d->when);
      // Before 2.23.0 its id had the day.
      snprintf(old, sizeof old, "estreia:%s:%s", it->imdb, d->when);
      if (wasWatched(old)) markWatched(id);
      if (dismissed(old)) markWatched(offKey(id));
      if (d->state == AG_DROP_SEEN) { take_out(id); continue; }
      if (d->state == AG_DROP_BEHIND) { markWatched(id); continue; }
      if (d->told) markWatched(id);   // on the list, and no longer new
      episodeWords(d, txt, sizeof txt);
      new_ones += by(id, AV_SCHEDULE, i18n(d->opens ? "New season" : "New episode"), txt, it->imdb);
    } }
  // Followed movies that became available to stream (arrival.c): the digital
  // release, or a later check finding them on a subscription/free service.
  // The date is in the id, so each arrival notifies once.
  { ChEvent ev[12];
    int q = arrival_events(ev, 12), i;
    for (i = 0; i < q; i++) {
      char id[72], txt[300], day[48];
      snprintf(id, sizeof id, "%s:%s:%s", ev[i].digital ? "digital" : "streaming", ev[i].imdb, ev[i].data);
      schedule_when(ev[i].data, day, sizeof day);
      if (ev[i].digital && ev[i].prov[0])
        snprintf(txt, sizeof txt, i18n("%s · digital release %s, on %s"), ev[i].title_text, day, ev[i].prov);
      else if (ev[i].digital)
        snprintf(txt, sizeof txt, i18n("%s · digital release %s"), ev[i].title_text, day);
      else
        snprintf(txt, sizeof txt, i18n("%s · now on %s"), ev[i].title_text, ev[i].prov);
      new_ones += by(id, AV_STREAM, i18n("Now streaming"), txt, ev[i].imdb);
    } }
  // This TV: Developer Mode, when it is running out and nothing extends it; and the setup
  // that came back after the app had been deleted.
  { char id[72], title[160], text[420];
    int say = devmode_notice(id, sizeof id, title, sizeof title, text, sizeof text);
    new_ones += about("devmode:", say ? id : NULL, title, text);
    say = trusted_notice(id, sizeof id, title, sizeof title, text, sizeof text);
    new_ones += about("servers:", say ? id : NULL, title, text);
    say = nord_down_notice(id, sizeof id, title, sizeof title, text, sizeof text);
    new_ones += about("nord:", say ? id : NULL, title, text); }
  if (backup_came_back()) {
    char id[72];
    snprintf(id, sizeof id, "setup:%ld", backup_came_back());
    new_ones += by(id, AV_TV, i18n("Your setup is back"),
                   i18n("The app was new on this TV, so your settings, rows, links and keys came back from the copy it keeps."), NULL);
  }
  pthread_mutex_unlock(&lock);
  toast(new_ones);
}

// The clock says what came, one after the other, three at most.
#define SAY_MS    6500.0f
static void sayIt(Uint32 now) {
  static Notice v[AV_MAX];
  static int nV;
  static float from;
  static Uint32 read_;
  IslandNote o;
  int fresh = 0, i, at;
  if (is_open || card || toastUntil <= 0.0f || (float)now >= toastUntil) return;
  if (from != toastUntil || now - read_ > 1000u) { from = toastUntil; read_ = now; nV = notices_all(v, AV_MAX); }
  while (fresh < nV && !v[fresh].watched) fresh++;
  if (!fresh || v[0].kind == AV_CRASH) return;    // that one waits in the list without a word
  at = (int)((sayFor - (toastUntil - (float)now)) / SAY_MS);
  i = at < 0 ? 0 : at >= fresh ? fresh - 1 : at;
  memset(&o, 0, sizeof o);
  o.kind = ISLAND_ALERT;
  snprintf(o.key, sizeof o.key, "a:%s", v[i].id);
  snprintf(o.title, sizeof o.title, "%s", v[i].title_text);
  snprintf(o.line, sizeof o.line, "%.239s", v[i].text);
  if (fresh > 1) snprintf(o.act, sizeof o.act, i18n("See all %d"), fresh);
  else snprintf(o.act, sizeof o.act, "%s", i18n("Open"));
  o.icon = notices_icon(v[i].kind);
  if (v[i].target[0] && v[i].kind != AV_UPDATE) alerts_art(v[i].target, o.poster, o.art, sizeof o.art);
  island_want(&o);
}

void notices_update(float dt, Uint32 now) {
  static Uint32 ultHarvest;
  entry = anim_spring(entry, is_open ? 1.0f : 0.0f, dt, NV_SPRING_SCREEN);
  cardA = anim_spring(cardA, card ? 1.0f : 0.0f, dt, NV_SPRING_SCREEN);
  if (now - ultHarvest > 2000) { ultHarvest = now; harvestLocal(); }
#ifdef NV_LIGHT
  channelNext = now + AV_CHANNEL_INTERVAL_MS;   // diagnostic build: no channel
#endif
  if (now >= channelNext && !channelLive) {
    channelLive = 1;
    channelNext = now + AV_CHANNEL_INTERVAL_MS;
    if (pthread_create(&threadChannel, NULL, threadChannelFn, NULL) == 0) pthread_detach(threadChannel);
    else channelLive = 0;
  }
  { float target = (toastUntil > 0.0f && (float)now < toastUntil && !is_open) ? 1.0f : 0.0f;
    toastA = settings_animations_reduced() ? target : anim_spring(toastA, target, dt, NV_SPRING_SCREEN);
    if (target == 0.0f && toastA < 0.01f && toastUntil > 0.0f && (float)now >= toastUntil) { toastUntil = 0.0f; toastN = 0; } }
  if (island_on()) sayIt(now);
  if (watchedDirty && !is_open) watchedWrite();
  notices_send_auto_step(now);
}

int  notices_is_open(void) { return is_open; }
void notices_open(void)  {
  is_open = 1; focus = 0; rol = 0.0f; toastUntil = 0.0f; toastN = 0;
  if (island_on()) alerts_open();
}
const char *notices_asked_open(void) {
  static char out2[24];
  if (!askedOpen[0]) return NULL;
  snprintf(out2, sizeof out2, "%s", askedOpen);
  askedOpen[0] = 0;
  return out2;
}
int notices_asked_play(void) { int p = askedPlay; askedPlay = 0; return p; }
int notices_asked(void) { int c = askedCode; askedCode = 0; return c; }

static void close_(void) {
  if (island_on()) alerts_close();       // there each one is read as it is selected
  else notices_mark_read();
  is_open = 0;
}

int notices_event(const SDL_Event *e) {
  SDL_Keycode k;
  int sc;
  if (card) return cardEvent(e);
  if (e->type != SDL_KEYDOWN) return is_open;
  k = e->key.keysym.sym; sc = e->key.keysym.scancode;
  if (!is_open) {
    // THE TOAST ON SCREEN is the only time BLUE/CH+ comes here: outside it
    // the two keys stay what they always were (Saved, guide section).
    if ((island_on() ? island_wanted() == ISLAND_ALERT : toastA > 0.5f) && !e->key.repeat &&
        (k == SDLK_s || sc == NV_SCANCODE_BLUE || sc == NV_SCANCODE_CH_UP || k == SDLK_PAGEUP)) {
      notices_open();
      return 1;
    }
    return 0;
  }
  if (e->key.repeat && k != SDLK_UP && k != SDLK_DOWN) return 1;
  if (k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE || sc == NV_SCANCODE_BACK ||
      k == SDLK_s || sc == NV_SCANCODE_BLUE) { close_(); return 1; }
  if (island_on()) { if (alerts_key(e)) close_(); return 1; }
  if (k == SDLK_UP)   { if (focus > 0) focus--; return 1; }
  if (k == SDLK_DOWN) { if (focus + 1 < n) focus++; return 1; }
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) {
    if (notices_list_ok(focus)) close_();
    return 1;
  }
  return 1;
}

// --- desenho -----------------------------------------------------------------------
#define AVP_W    760.0f
#define AVP_X    (NV_SCREEN_W - AVP_W)
#define AVP_MARG  48.0f
#define AVP_TOP 176.0f

const char *notices_icon(int kind) {
  switch (kind) {
    case AV_REC:    return "recomendar";
    case AV_SCHEDULE: return "lembrete";
    case AV_STREAM: return "aj_circle-play";
    case AV_TV:     return "aj_monitor-cog";
    case AV_UPDATE: return "avancar";
    case AV_CRASH:  return "fluxo";
    default:        return "menu_settings";
  }
}

static void drawToast(Uint32 now) {
  // NOTICE WITH HIERARCHY: icon + context + count + action. The one-line version
  // was functional, but looked like a small caption lost in the corner of the
  // TV. The block now reads in two beats: "Central de avisos" as
  // context, then the count in larger body text, and finally the drawn key.
  // The key is still the blue disc of the LG or the CH+ rocker of the Samsung, not
  // text — "BLUE" is a color to hunt for among four.
  //
  // PULSES in the accent color (owner: "sort of blink with the color to get
  // attention"): the diffuse light and the dot breathe at ~1 Hz. No real blinking
  // — switching on/off in a TV corner reads as a defect; breathing reads as
  // "there is something here".
  // Compacted 2026-12-06 (Roro: toasts too big): 84 px tall instead of 104.
  char txt[120];
  TxtLine cab, t1, t2;
  float w, h = 84.0f, x, y, ar, ag, ab, pulse, side = 34.0f;
  float ink;
  GfxRect block;
  if (toastA < 0.01f) return;
  ink = settings_accent_ink(&ar, &ag, &ab);
  pulse = settings_animations_reduced() ? 0.5f :
          0.5f + 0.5f * sinf((float)now * (2.0f * 3.14159265f / 1100.0f));
  snprintf(txt, sizeof txt, toastN == 1 ? i18n("%d new notice") : i18n("%d new notices"), toastN);
  cab = txt_line(TXT_CAPTION2, i18n("Notice center"), 156, 160, 172, 255);
  t1 = txt_line(TXT_BODY, txt, (int)(ink * 255.0f + 0.5f),
                 (int)(ink * 255.0f + 0.5f), (int)(ink * 255.0f + 0.5f), 255);
  t2 = txt_line(TXT_CAPTION2, i18n("abre"), 178, 181, 190, 255);
  w = 20.0f + 44.0f + 14.0f + (cab.w > t1.w ? cab.w : t1.w) +
      26.0f + side + 10.0f + t2.w + 20.0f;
  // TOP RIGHT CORNER: the notice stays out of the scene and does not compete with
  // the content rows. The entrance comes from above, with enough distance to be
  // read as a component and not as text that flashed in the corner.
  x = NV_SCREEN_W - 64.0f - w;
  y = 40.0f - (1.0f - toastA) * 32.0f;
  block = (GfxRect){ x, y, w, h };
  // Diffuse accent light breathing BEHIND the pill, in place of the 2 px
  // ring: the app's new language has no rings (owner, 21/09/2026), and a
  // stain that grows and fades calls attention as much as the ring without
  // drawing a border.
  gfx_rect((GfxRect){ x - h * 0.7f, y - h * 0.7f, w + h * 1.4f, h * 2.4f }, 0, GFX_SHADOW,
           1.0f, 0, 0, 0.5f, ar, ag, ab, (0.07f + 0.13f * pulse) * toastA);
  gfx_color(block, 24.0f / h, 0.055f, 0.058f, 0.068f, 0.98f * toastA);
  // Notification icon: ONLY THE BELL, no disc (owner, 23/09/2026: "leave just
  // the little bell with no background"). The bell takes the highlight color and
  // grows to take the disc's place; the pulsing dot follows in the same color.
  { GfxRect ic = { x + 20.0f, y + 20.0f, 44.0f, 44.0f };
    float d = 5.0f + 3.0f * pulse;
    // (23/09) FILLED bell from Phosphor (bell-fill, MIT) in art/icones/
    // sino.png, in place of the thin-outline GFX_BELL — the owner asked to "remove
    // the bell outline and use a nicer bell".
    gfx_icon((GfxRect){ ic.x + 5.0f, ic.y + 5.0f, 34.0f, 34.0f }, "sino",
              ar, ag, ab, toastA);
    gfx_color((GfxRect){ ic.x + ic.w - d - 1.0f, ic.y - d * 0.5f, d, d },
            0.5f, ar, ag, ab, 0.90f * toastA); }
  txt_draw_alpha(cab, x + 78.0f, y + 14.0f, toastA);
  txt_draw_alpha(t1, x + 78.0f, y + 40.0f, toastA);
  { float ax = x + w - 20.0f - side - 10.0f - t2.w;
    sintro_key_shortcut(ax, y + (h - side) * 0.5f, side, toastA);
    txt_draw_alpha(t2, ax + side + 10.0f, y + (h - t2.h) * 0.5f, toastA); }
}

// THE LIST, drawn inside any box: the own panel uses it, and the AVISOS tab
// of the Saved panel too (owner's request: open whenever wanted, without
// depending on the toast). `foco` belongs to the caller; -1 = no row in focus.
#define AVL_ROW 164.0f
// THE FOCUSED ROW OF A CHANNEL NOTICE GROWS to the full text (20/09/2026,
// seen in the preview of the 1.3.4-rc1 notice: two lines cut off precisely the
// "where to download"). The others stay at AVL_ROW. The expanded height is measured
// in the drawing (txt_block returns what it occupied) and applies from the next
// frame — the host's spring swallows the difference frame.
#define AVL_LINES_CHANNEL 8
static float heightChannelFocus = AVL_ROW + 4.0f * 27.0f;
static int ehChannelExpandable(int i) { return i >= 0 && i < n && (items[i].kind == AV_CHANNEL || items[i].kind == AV_TV); }
float notices_list_height_line(int line, int focusLine) {
  float h = AVL_ROW;
  pthread_mutex_lock(&lock);
  if (line == focusLine && ehChannelExpandable(line)) h = heightChannelFocus;
  pthread_mutex_unlock(&lock);
  return h;
}
float notices_list_y(int line, int focusLine) {
  float y = 0.0f;
  int i;
  for (i = 0; i < line; i++) y += notices_list_height_line(i, focusLine);
  return y;
}
float notices_list_height(void) {
  pthread_mutex_lock(&lock);
  { float h = n > 0 ? (float)n * AVL_ROW : 60.0f; pthread_mutex_unlock(&lock); return h; }
}
int notices_list_n(void) { int k; pthread_mutex_lock(&lock); k = n; pthread_mutex_unlock(&lock); return k; }

void notices_list_draw(float x, float y0, float w, float a, int focusLine) {
  float ar, ag, ab;
  int i;
  // Ink over the highlight: white, unless the highlight is white
  // (settings_accent_ink). `tf` is the main text, `ts` the secondary.
  settings_accent(&ar, &ag, &ab);
  int tf = settings_ink_focus(), ts = settings_ink_focus2();
  pthread_mutex_lock(&lock);
  if (n == 0) {
    TxtLine t = txt_line(TXT_CAPTION, i18n("Nothing for now."), 150, 153, 162, 255);
    txt_draw_alpha(t, x, y0, a);
  }
  { float y = y0;
  for (i = 0; i < n; i++) {
    const Notice *av = &items[i];
    int f = (i == focusLine);
    int expands = f && ehChannelExpandable(i);
    float rowH = expands ? heightChannelFocus : AVL_ROW;
    GfxRect row = { x, y, w, rowH - 10.0f };
    const char *action = NULL;
    // The selected card uses an opaque accent fill; the reduced halo stays behind
    // it and does not leak onto neighboring notices.
    if (f) {
      button_light(row, .4f, a);
      gfx_color(row, 14.0f / row.h, ar, ag, ab, a);
    } else {
      gfx_color(row, 14.0f / row.h, .062f, .066f, .079f, .92f * a);
    }
    gfx_color((GfxRect){ x + 20.0f, y + 22.0f, 52.0f, 52.0f }, 0.5f,
            0.12f, 0.13f, 0.15f, a);
    gfx_icon((GfxRect){ x + 32.0f, y + 34.0f, 28.0f, 28.0f }, notices_icon(av->kind),
              f ? tf / 255.0f : 0.62f, f ? tf / 255.0f : 0.80f,
              f ? tf / 255.0f : 0.96f, a);
    // NEW = a dot in the accent color stuck to the icon, not a pill with a
    // word: the word competed with the title and the dot is the vocabulary
    // the Social tab already uses for "which of them is new".
    if (!av->watched && !f) gfx_color((GfxRect){ x + 62.0f, y + 18.0f, 14.0f, 14.0f }, 0.5f, ar, ag, ab, a);
    { TxtLine t = txt_line_cut(TXT_BODY, av->title_text, f ? tf : 240, f ? tf : 241, f ? tf : 245, 255, w - 116.0f);
      txt_draw_alpha(t, x + 92.0f, y + 16.0f, a); }
    if (expands) {
      float h = txt_block(TXT_CAPTION, av->text, ts, ts, ts, x + 92.0f, y + 50.0f, w - 116.0f, 27.0f, a, AVL_LINES_CHANNEL);
      float new2 = 50.0f + h + (av->kind == AV_TV ? 68.0f : 34.0f);   // with a line for what OK does
      if (new2 < AVL_ROW) new2 = AVL_ROW;
      heightChannelFocus = new2;
    }
    else if (f) txt_block(TXT_CAPTION, av->text, ts, ts, ts, x + 92.0f, y + 50.0f, w - 116.0f, 27.0f, a, 2);
    else        txt_block(TXT_CAPTION, av->text, 150, 153, 162, x + 92.0f, y + 50.0f, w - 116.0f, 27.0f, a, 2);
    switch (av->kind) {
      case AV_REC:    action = i18n("OK opens Saved"); break;
      case AV_SCHEDULE:
      case AV_STREAM: action = i18n("OK opens the title"); break;
      case AV_UPDATE: action = i18n("OK opens the update"); break;
      case AV_CRASH:  action = sendState == 1 ? i18n("Sending…") : sendState == 2 ? i18n("Log sent. Thank you.")
                           : sendState == 3 ? i18n("Could not send. OK tries again.") : i18n("OK sends the log"); break;
      case AV_TV:     if (!strncmp(av->id, "devmode:", 8))
                        action = devmode_busy() ? i18n("Extending…")
                               : devmode_state() == DEVMODE_KNOWN ? i18n("OK tries again") : i18n("OK opens LG's app");
                      else if (!strncmp(av->id, "servers:", 8) && trusted_can_allow()) action = i18n("OK allows it");
                      else if (!strncmp(av->id, "nord:", 5) && nord_down_action()) action = i18n(nord_down_action());
                      break;
      default: break;
    }
    if (action) {
      TxtLine t = txt_line(TXT_CAPTION2, action, f ? ts : 168,
                             f ? ts : 172, f ? ts : 182, 255);
      txt_draw_alpha(t, x + 92.0f, y + row.h - 34.0f, a * 0.95f);
    }
    y += rowH;
  } }
  pthread_mutex_unlock(&lock);
}

// OK on a row, for whoever hosts the list (the own panel or the Saved
// tab). Returns 1 when the row asked the host to CLOSE (the action
// opens something else); 0 when the list continues (channel, log sending).
int notices_list_ok(int line) {
  Notice a;
  int ha = 0;
  pthread_mutex_lock(&lock);
  if (line >= 0 && line < n) { a = items[line]; ha = 1; }
  pthread_mutex_unlock(&lock);
  if (!ha) return 0;
  switch (a.kind) {
    case AV_REC:    askedCode = NOTICES_OPEN_SAVED; return 1;
    case AV_UPDATE: askedCode = NOTICES_OPEN_UPDATE; return 1;
    case AV_SCHEDULE:
    case AV_STREAM: snprintf(askedOpen, sizeof askedOpen, "%s", a.target); return 1;
    case AV_CRASH:
      if (sendState == 0 || sendState == 3) {
        sendState = 1;
        if (pthread_create(&threadSend, NULL, sendLog, NULL) == 0) pthread_detach(threadSend);
        else sendState = 3;
      }
      return 0;
    case AV_TV: if (!strncmp(a.id, "devmode:", 8)) devmode_extend(); else if (!strncmp(a.id, "servers:", 8)) trusted_allow(); else if (!strncmp(a.id, "nord:", 5)) nord_down_act(); return 0;
    default: return 0;
  }
}

// --- for alerts.c -------------------------------------------------------------
static int twice(const Notice *v, int k, const Notice *a) {   // a reminder and a premiere: one episode
  for (int i = 0; i < k; i++)
    if (a->target[0] && v[i].kind == a->kind && !strcmp(v[i].target, a->target) && !strcmp(v[i].text, a->text)) return 1;
  return 0;
}
int notices_all(Notice *out, int max) {
  int k = 0;
  pthread_mutex_lock(&lock);
  // New before seen; in each, something to watch before what is about the app.
  for (int turn = 0; turn < 4; turn++)
    for (int i = n - 1; i >= 0 && k < max; i--) {
      int about_ = !(items[i].kind == AV_SCHEDULE || items[i].kind == AV_STREAM || items[i].kind == AV_REC);
      if (2 * (items[i].watched != 0) + about_ == turn && !twice(out, k, &items[i])) out[k++] = items[i];
    }
  pthread_mutex_unlock(&lock);
  return k;
}
const char *notices_action(const Notice *a) {
  switch (a->kind) {
    case AV_REC:      return i18n("See it");
    case AV_SCHEDULE: return i18n("Open");
    case AV_STREAM:   return i18n("Watch now");
    case AV_UPDATE:   return i18n("Update");
    case AV_CRASH:    return sendState == 1 ? i18n("Sending…") : sendState == 2 ? i18n("Sent")
                           : sendState == 3 ? i18n("Try again") : i18n("Send log");
    case AV_TV:       if (!strncmp(a->id, "servers:", 8)) return trusted_can_allow() ? i18n("Allow it") : NULL;
                      if (!strncmp(a->id, "nord:", 5)) return nord_down_action() ? i18n(nord_down_action()) : NULL;
                      return strncmp(a->id, "devmode:", 8) ? NULL : devmode_busy() ? i18n("Extending…")
                           : devmode_state() == DEVMODE_KNOWN ? i18n("Try again") : i18n("Open LG's app");
    default:          return NULL;
  }
}
int notices_do(const Notice *a) {
  int line = -1, closes;
  pthread_mutex_lock(&lock);
  for (int i = 0; i < n; i++) if (!strcmp(items[i].id, a->id)) line = i;
  pthread_mutex_unlock(&lock);
  if (line < 0) return 0;
  closes = notices_list_ok(line);
  askedPlay = closes && a->kind == AV_STREAM;
  return closes;
}
void notices_seen(const Notice *a) {
  int hit = 0;
  pthread_mutex_lock(&lock);
  for (int i = 0; i < n; i++)
    if (!items[i].watched && (!strcmp(items[i].id, a->id) ||
        (a->target[0] && items[i].kind == a->kind && !strcmp(items[i].target, a->target) && !strcmp(items[i].text, a->text)))) {
      items[i].watched = 1; markWatched(items[i].id); hit = 1;
    }
  pthread_mutex_unlock(&lock);
  // The reminder was given: its card has nothing left to say (schedule_notice.h).
  if (hit && a->kind == AV_SCHEDULE) schedule_mark_notified(a->target);
}
void notices_dismiss(const char *id) {
  Notice a;
  int have = 0;
  pthread_mutex_lock(&lock);
  for (int i = 0; i < n; i++) if (!strcmp(items[i].id, id)) { a = items[i]; have = 1; }
  if (have)
    for (int i = n - 1; i >= 0; i--)
      if (!strcmp(items[i].id, id) || (a.target[0] && items[i].kind == a.kind && !strcmp(items[i].target, a.target) && !strcmp(items[i].text, a.text))) {
        char gone[72];
        snprintf(gone, sizeof gone, "%s", items[i].id);
        markWatched(gone); markWatched(offKey(gone));
        take_out(gone);
      }
  pthread_mutex_unlock(&lock);
}
int notices_new_posters(char (*poster)[512], int max) {
  static char kept[2][512];
  static int nKept;
  static Uint32 at;
  Uint32 now = SDL_GetTicks();
  int k;
  if (!at || now - at > 400u) {
    char ids[2][24];
    int nIds = 0;
    at = now ? now : 1u;
    pthread_mutex_lock(&lock);
    for (int i = n - 1; i >= 0 && nIds < 2; i--)
      if (!items[i].watched && items[i].target[0] && items[i].kind != AV_UPDATE &&
          !(nIds && !strcmp(ids[0], items[i].target))) snprintf(ids[nIds++], sizeof ids[0], "%s", items[i].target);
    pthread_mutex_unlock(&lock);
    for (k = nKept = 0; k < nIds; k++) {
      char art[512];
      alerts_art(ids[k], kept[nKept], art, sizeof art);
      if (kept[nKept][0]) nKept++;
    }
  }
  for (k = 0; k < nKept && k < max; k++) memcpy(poster[k], kept[k], 512);
  return k;
}

// All read: the host calls on close (the own panel and the tab).
void notices_mark_read(void) {
  int i;
  pthread_mutex_lock(&lock);
  for (i = 0; i < n; i++) { items[i].watched = 1; markWatched(items[i].id); }
  pthread_mutex_unlock(&lock);
}

void notices_draw(Uint32 now) {
  float a = anim_clamp(entry, 0.0f, 1.0f), dx;
  if (toastPending && !is_open && !card) {
    toastPending = 0;
    sayFor = SAY_MS * (float)(toastN > 3 ? 3 : toastN < 1 ? 1 : toastN);
    toastUntil = (float)now + (island_on() ? sayFor : AV_TOAST_MS);
  }
  if (island_on()) {
    alerts_behind(now);
    island_draw(now);
    alerts_draw(now);
    cardDraw();
    return;
  }
  if (!card) drawToast(now);
  if (a < 0.01f) { cardDraw(); return; }
  dx = (1.0f - a) * 80.0f;
  gfx_color((GfxRect){ 0, 0, NV_SCREEN_W, NV_SCREEN_H }, 0.0f, 0, 0, 0, 0.45f * a);
  // The panel keeps a soft ambient light; the cards and controls adopt
  // the new tonal surface without removing the layer's approved depth.
  { float ar, ag, ab; settings_accent(&ar, &ag, &ab);
    GfxRect p = { AVP_X + dx, 24.0f, AVP_W, NV_SCREEN_H - 48.0f };
    gfx_color(p, 28.0f / AVP_W, 0.055f, 0.058f, 0.068f, 0.94f * a);
    gfx_light_corner(p, 28.0f / AVP_W, AVP_W * 0.9f, -AVP_W * 0.1f, AVP_W * 0.65f, ar, ag, ab, 0.22f * a); }
  { TxtLine t = txt_line(TXT_HEADLINE, i18n("Alerts"), 240, 242, 248, 255);
    txt_draw_alpha(t, AVP_X + dx + AVP_MARG, 64.0f, a); }
  txt_block(TXT_CAPTION, i18n("Recommendations, premieres and app updates."),
            150, 153, 162, AVP_X + dx + AVP_MARG, 118.0f, AVP_W - 2 * AVP_MARG, 28.0f, a, 2);
  gfx_crop(AVP_X + dx, AVP_TOP - 8.0f, AVP_W, NV_SCREEN_H - 80.0f - AVP_TOP + 8.0f);
  { float areaH = NV_SCREEN_H - 80.0f - AVP_TOP;
    float end_pos = notices_list_y(focus, focus) + notices_list_height_line(focus, focus);
    float target = end_pos > areaH ? end_pos - areaH : 0.0f;
    rol += (target - rol) * 0.25f; }
  notices_list_draw(AVP_X + dx + AVP_MARG, AVP_TOP - rol, AVP_W - 2 * AVP_MARG, a, focus);
  gfx_no_crop();
  { TxtLine t = txt_line_cut(TXT_CAPTION2, i18n("Closing marks everything as read"),
                                 140, 144, 154, 255, AVP_W - 2 * AVP_MARG);
    txt_draw_alpha(t, AVP_X + dx + AVP_MARG, NV_SCREEN_H - 62.0f, a * 0.85f); }
  cardDraw();
}

// --- envio manual (Ajustes) ---------------------------------------------------
int notices_send_state(void) { return sendState; }
// Reads nv-log from localStorage into logCurrent (main thread; Tizen only).
static void readLogCurrent(void) {
#ifdef __EMSCRIPTEN__
  free(logCurrent);
  logCurrent = (char *)EM_ASM_PTR({
    try {
      var t = localStorage.getItem('nv-log') || '';
      if (t.length > $0) t = t.slice(t.length - $0);
      var b = new TextEncoder().encode(t);
      var p = _malloc(b.length + 1);
      if (!p) return 0;
      HEAPU8.set(b, p);
      HEAPU8[p + b.length] = 0;
      return p;
    } catch (e) { return 0; }
  }, AV_LOG_MAX);
#endif
}

// AUTOMATIC SEND STEP, from the main loop. With the setting on: once,
// the log of the PREVIOUS session (and that of the session that crashed, when it
// crashed); then this session's every minute. Never two sends at the same time,
// and never on top of a manual send in progress.
void notices_send_auto_step(Uint32 now) {
  static int prevDone;
  static Uint32 next;
  if (!settings_send_auto() || !NV_REC_URL[0] || sendState == 1) return;
  if (!prevDone) {
    prevDone = 1;
    next = now + 60000;
    { int has;
#ifdef __EMSCRIPTEN__
      if (!logPrev) readLogPrev();
      has = logPrev && logPrev[0];
#else
      { FILE *f = fopen(AV_LOG_PREV, "rb"); has = f != NULL; if (f) fclose(f); }
#endif
    if (has) {
      sendState = 1;
      if (pthread_create(&threadSend, NULL, sendLog, (void *)&AUTO_PREV) == 0) pthread_detach(threadSend);
      else sendState = 0;
    } }
    return;
  }
  if (now < next) return;
  // 1 min on Tizen (that is where data is missing); 5 min on LG — the LG log with
  // the player open fills the 200 KB in under a minute (haylereader,
  // 20/09: 200 KB per minute of [video] events).
#ifdef __EMSCRIPTEN__
  // After the first 5 minutes, every 5 also on Tizen: every minute the
  // whole log (up to 200 KB) went up again — 18 sends in 16 minutes from
  // one TV in the 24/09 logs alone, almost all repeating what had already gone.
  next = now + (now < 300000 ? 60000 : 300000);
#else
  next = now + 300000;
#endif
  readLogCurrent();
  fflush(stdout);
  sendState = 1;
  if (pthread_create(&threadSend, NULL, sendLog, (void *)&AUTO_CURRENT) == 0) pthread_detach(threadSend);
  else sendState = 0;
}

void notices_send_log_current(void) {
  if (sendState == 1) return;
#ifdef __EMSCRIPTEN__
  // Main thread: it is the only one with localStorage. The shell writes nv-log every
  // 10 s, so what goes is the log up to the last write.
  free(logCurrent);
  logCurrent = (char *)EM_ASM_PTR({
    try {
      var t = localStorage.getItem('nv-log') || '';
      if (t.length > $0) t = t.slice(t.length - $0);
      var b = new TextEncoder().encode(t);
      var p = _malloc(b.length + 1);
      if (!p) return 0;
      HEAPU8.set(b, p);
      HEAPU8[p + b.length] = 0;
      return p;
    } catch (e) { return 0; }
  }, AV_LOG_MAX);
#endif
  fflush(stdout);   // what this thread has already printed goes into the file before reading
  sendState = 1;
  if (pthread_create(&threadSend, NULL, sendLog, (void *)&CURRENT) == 0) pthread_detach(threadSend);
  else sendState = 3;
}
