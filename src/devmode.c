#include "devmode.h"
#include "data.h"
#include "js.h"
#include "lang.h"
#include "net.h"
#include <SDL2/SDL.h>
#include <ctype.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define FILE_HERE  "devmode.txt"
#define LUNA_PUB   "/usr/bin/luna-send-pub"
#define ASK_URL    "https://developer.lge.com/secure/CheckDevModeSession.dev?sessionToken="
#define EXTEND_URL "https://developer.lge.com/secure/ResetDevModeSession.dev?sessionToken="
#define DAY        86400L
#define FULL       (DEVMODE_HOURS * 3600L)
#define EXTEND_AT  (FULL - 4 * DAY)      // under this it is extended; above, it just was
#define WARN_AT    (14 * DAY)
#define FIRST_MS   20000u                // the app's start has better uses for the network
#define AGAIN_MS   (24u * 3600u * 1000u)
#define SOON_MS    (60u * 1000u)
#define OFFLINE_MS (30u * 60u * 1000u)

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static DevmodeState state;
static int busy, extended = -1, started;
static int failed;                       // tries in a row that got nowhere; two are worth a notice
static long left, asked, first;          // what LG said, when; and the estimate's start
static long worked;                      // when it was last extended from here
static int said = -1;                    // what came of the last OK in Settings, and when
static Uint32 saidAt;
static Uint32 next;

static const char *folder(void) {
  const char *f = getenv("NV_DEVMODE_DIR");
  return f && f[0] ? f : "/var/luna/preferences";
}

// The session's token, or 0. The file also exists empty, as a plain "it is on".
static int token(char *dst, size_t size) {
  char path[300];
  FILE *f;
  size_t n;
  snprintf(path, sizeof path, "%s/devmode_enabled", folder());
  if (!(f = fopen(path, "r"))) return 0;
  n = fread(dst, 1, size - 1, f);
  fclose(f);
  while (n && isspace((unsigned char)dst[n - 1])) n--;
  dst[n] = 0;
  if (n < 16) return 0;
  for (size_t i = 0; i < n; i++) if (!isalnum((unsigned char)dst[i])) return 0;
  return 1;
}

long devmode_seconds(const char *hms) {
  int h, m, s, end = 0;
  if (!hms || sscanf(hms, "%d:%d:%d%n", &h, &m, &s, &end) != 3 || hms[end]) return -1;
  if (h < 0 || h > 100000 || m < 0 || m > 59 || s < 0 || s > 59) return -1;
  return h * 3600L + m * 60 + s;
}

// 1 = the session lives (*secs, when the answer has a time), 0 = LG knows no such session,
// -1 = no answer that means anything.
static int ask(const char *what, const char *tok, long *secs) {
  char url[400], result[24] = "", code[24] = "", msg[64] = "", *body;
  int r = -1;
  long v;
  snprintf(url, sizeof url, "%s%s", what, tok);
  body = net_download(url, 20);
  memset(url, 0, sizeof url);
  if (!body) return -1;
  js_text(body, NULL, "result", result, sizeof result);
  js_text(body, NULL, "errorCode", code, sizeof code);
  js_text(body, NULL, "errorMsg", msg, sizeof msg);
  if (!strcmp(result, "success")) {
    r = 1;
    if (secs && (v = devmode_seconds(msg)) >= 0) *secs = v;
    else if (secs) r = -1;
  } else if (!strcmp(code, "ERR_005")) r = 0;     // "Check user session"; other failures are LG's own
  free(body);
  return r;
}

static void store(void) {                // with the lock
  char t[200];
  snprintf(t, sizeof t, "first %ld\nasked %ld\nleft %ld\nextended %d\nworked %ld\n", first, asked, left, extended, worked);
  data_write(FILE_HERE, t);
}

static void restore(void) {
  char *t = data_read(FILE_HERE), path[600];
  struct stat st;
  first = asked = left = worked = 0; extended = -1; failed = 0;
  if (t) {
    const char *p;
    if ((p = strstr(t, "first ")))    first = atol(p + 6);
    if ((p = strstr(t, "asked ")))    asked = atol(p + 6);
    if ((p = strstr(t, "left ")))     left = atol(p + 5);
    if ((p = strstr(t, "extended "))) extended = atoi(p + 9);
    if ((p = strstr(t, "worked ")))   worked = atol(p + 7);
    free(t);
  }
  if (first <= 0) {
    // Before 2.8 nobody counted: this installation's own name is as old as it is.
    first = data_path(path, sizeof path, "cliente.txt") && !stat(path, &st) ? (long)st.st_mtime : (long)time(NULL);
  }
  if (asked > 0) state = DEVMODE_KNOWN;
}

static void *work(void *force) {
  char tok[160];
  long secs = 0;
  int r = -1, done = -1;
  if (!token(tok, sizeof tok)) {
    pthread_mutex_lock(&lock);
    state = DEVMODE_GUESS;
    store();
    busy = 0; next = SDL_GetTicks() + AGAIN_MS;
    pthread_mutex_unlock(&lock);
    printf("[devmode] on, but its session can't be read from here\n"); fflush(stdout);
    return NULL;
  }
  r = ask(ASK_URL, tok, &secs);
  // "No such session" is what makes the TV delete the app, and too big a thing to say on one answer.
  if (r == 0) { SDL_Delay(4000); r = ask(ASK_URL, tok, &secs); }
  if (r == 1 && (force || secs < EXTEND_AT)) {
    long now = secs;
    done = ask(EXTEND_URL, tok, NULL) == 1 && ask(ASK_URL, tok, &now) == 1 && now >= EXTEND_AT;
    if (done) secs = now;
  }
  memset(tok, 0, sizeof tok);
  pthread_mutex_lock(&lock);
  if (r >= 0) {
    state = r ? DEVMODE_KNOWN : DEVMODE_OVER;
    asked = r ? (long)time(NULL) : 0; left = secs;
    if (done >= 0) extended = done;
    if (done == 1) worked = asked;
    failed = done == 0 ? 2 : 0;
    store();
  } else {
    failed++;
    if (state == DEVMODE_ASKING || force) extended = 0;
  }
  if (force) { said = done == 1; saidAt = SDL_GetTicks(); }
  next = SDL_GetTicks() + (r == 1 ? AGAIN_MS : failed == 1 ? SOON_MS : OFFLINE_MS);
  busy = 0;
  pthread_mutex_unlock(&lock);
  printf("[devmode] %s", r < 0 ? "no answer from LG" : r ? "" : "LG knows no session: the TV may delete its apps when it starts");
  if (r == 1) printf("%ld h left%s", secs / 3600, done == 1 ? ", extended just now" : done == 0 ? ", could not be extended" : "");
  printf("\n"); fflush(stdout);
  return NULL;
}

// A TV that doesn't show the token still has LG's app, which extends it itself when it is
// opened this way (the same as its EXTEND button). It comes to the front.
static void *openLg(void *u) {
  char said[300] = "";
  int ok;
  FILE *f = popen(LUNA_PUB " -n 1 luna://com.webos.applicationManager/launch "
                  "'{\"id\":\"com.palmdts.devmode\",\"params\":{\"extend\":true}}' 2>&1", "r");
  (void)u;
  if (f) { said[fread(said, 1, sizeof said - 1, f)] = 0; pclose(f); }
  ok = strstr(said, "\"returnValue\":true") || strstr(said, "\"returnValue\": true");
  pthread_mutex_lock(&lock);
  if (ok && state == DEVMODE_GUESS) { first = (long)time(NULL); store(); }
  extended = ok; busy = 0;
  pthread_mutex_unlock(&lock);
  printf("[devmode] opening LG's app: %.250s\n", said[0] ? said : "no answer"); fflush(stdout);
  return NULL;
}

static void run(void *(*what)(void *), void *arg) {   // with the lock
  pthread_t t;
  if (busy) return;
  busy = 1;
  if (pthread_create(&t, NULL, what, arg) == 0) pthread_detach(t);
  else busy = 0;
}

void devmode_start(void) {
  pthread_mutex_lock(&lock);
  started = 1;
  state = access(folder(), F_OK) && access("/media/developer", F_OK) ? DEVMODE_ABSENT : DEVMODE_ASKING;
  if (state != DEVMODE_ABSENT) restore();
  next = SDL_GetTicks() + FIRST_MS;
  pthread_mutex_unlock(&lock);
}

void devmode_step(unsigned now) {
  pthread_mutex_lock(&lock);
  if (started && state != DEVMODE_ABSENT && !busy && (Sint32)(now - next) >= 0) run(work, NULL);
  pthread_mutex_unlock(&lock);
}

void devmode_extend(void) {
  pthread_mutex_lock(&lock);
  if (state == DEVMODE_GUESS || state == DEVMODE_OVER) run(openLg, NULL);
  else if (state != DEVMODE_ABSENT) run(work, (void *)1);
  pthread_mutex_unlock(&lock);
}

void devmode_end(void) { pthread_mutex_lock(&lock); started = 0; pthread_mutex_unlock(&lock); }

static long leftNow(void) {              // with the lock
  long now = (long)time(NULL), from = state == DEVMODE_KNOWN ? asked : first;
  long l = (state == DEVMODE_KNOWN ? left : FULL) - (now > from ? now - from : 0);
  return (state == DEVMODE_KNOWN || state == DEVMODE_GUESS) && l > 0 ? l : 0;
}

DevmodeState devmode_state(void) { pthread_mutex_lock(&lock); DevmodeState s = state; pthread_mutex_unlock(&lock); return s; }
int  devmode_busy(void)     { pthread_mutex_lock(&lock); int b = busy; pthread_mutex_unlock(&lock); return b; }
int  devmode_extended(void) { pthread_mutex_lock(&lock); int e = extended; pthread_mutex_unlock(&lock); return e; }
long devmode_extended_when(void) { pthread_mutex_lock(&lock); long w = worked; pthread_mutex_unlock(&lock); return w; }
int  devmode_said(void) {
  pthread_mutex_lock(&lock);
  int s = said >= 0 && SDL_GetTicks() - saidAt < 60000u ? said : -1;
  pthread_mutex_unlock(&lock);
  return s;
}
long devmode_left(void)     { pthread_mutex_lock(&lock); long l = leftNow(); pthread_mutex_unlock(&lock); return l; }

int devmode_notice(char *id, unsigned nId, char *title, unsigned nTitle, char *text, unsigned nText) {
  DevmodeState s;
  long l, end;
  int days, step, tried, old;
  pthread_mutex_lock(&lock);
  s = state; l = leftNow(); tried = failed >= 2;
  old = s == DEVMODE_KNOWN && (long)time(NULL) - asked > 2 * DAY;
  end = (s == DEVMODE_KNOWN ? asked + left : s == DEVMODE_GUESS ? first + FULL : (long)time(NULL)) / DAY;
  pthread_mutex_unlock(&lock);
  if (s == DEVMODE_OVER) {
    snprintf(id, nId, "devmode:over:%ld", end);
    snprintf(title, nTitle, "%s", i18n("Developer Mode has ended"));
    snprintf(text, nText, "%s", i18n("The TV may delete Roroflix the next time it starts. Open LG's Developer Mode app now, sign in and turn it on again."));
    return 1;
  }
  // An old number alone is no reason to worry anybody: something else may have extended it
  // since. When LG doesn't answer either, the notice says "may".
  if ((s != DEVMODE_KNOWN && s != DEVMODE_GUESS) || (s == DEVMODE_KNOWN && !tried) || l >= WARN_AT) return 0;
  days = (int)((l + DAY - 1) / DAY);
  step = days > 7 ? 14 : days > 3 ? 7 : days > 1 ? 3 : 1;
  snprintf(id, nId, "devmode:%ld:%d", end, step);
  if (s == DEVMODE_GUESS || old) {
    snprintf(title, nTitle, "%s", i18n("Check Developer Mode"));
    snprintf(text, nText, "%s", s == DEVMODE_GUESS
             ? i18n("Its time may be nearly up, unless something else extends it. Roroflix can't see it on this TV. OK opens LG's app, which extends it.")
             : i18n("Its time may be nearly up, unless something else extended it. LG doesn't answer. OK tries again, or press Extend in LG's Developer Mode app."));
    return 1;
  }
  snprintf(title, nTitle, i18n(days == 1 ? "Developer Mode ends in %d day" : "Developer Mode ends in %d days"), days);
  snprintf(text, nText, "%s", i18n("Then the TV deletes Roroflix. Extending it from here didn't work. OK tries again, or press Extend in LG's Developer Mode app."));
  return 1;
}
