#include "tvstore.h"
#include "js.h"
#include "net.h"
#include <SDL2/SDL.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MOST     (700 * 1024)            // the service takes a megabyte of text
#define WAKE_MS  9000u                   // Node takes a few seconds on the TV

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static char why[160];

static void say(const char *what) {
  pthread_mutex_lock(&lock);
  snprintf(why, sizeof why, "%s", what);
  pthread_mutex_unlock(&lock);
  if (what[0]) { printf("[tvstore] %s\n", what); fflush(stdout); }
}
void tvstore_why(char *dst, size_t size) {
  pthread_mutex_lock(&lock);
  snprintf(dst, size, "%s", why);
  pthread_mutex_unlock(&lock);
}

static const char *at(const char *what, char *url, size_t size) {
  const char *test = getenv("NV_SERVICE");
  snprintf(url, size, "%s%s", test && test[0] ? test : "http://127.0.0.1:2742", what);
  return url;
}

static int awake(void) {
  char url[200], *t = net_download(at("/health", url, sizeof url), 2);
  int ok = t && !strcmp(t, "ok");
  free(t);
  return ok;
}

static int wake(void) {
  Uint32 start = SDL_GetTicks();
  if (awake()) return 1;
  // Not waited for: a bus that never answers would hold this thread for good.
  if (system("/usr/bin/luna-send-pub -n 1 luna://com.bestnuvio.app.plugin/ping '{}' >/dev/null 2>&1 &")) return 0;
  while (SDL_GetTicks() - start < WAKE_MS) {
    SDL_Delay(250);
    if (awake()) return 1;
  }
  return 0;
}

// The answer when it is a yes, or NULL.
static char *ask(const char *json) {
  int status = 0;
  char *t, said[150] = "", ok[8] = "", url[200];
  if (!wake()) { say("the app's service doesn't start"); return NULL; }
  t = net_post_st(at("/setup", url, sizeof url), 40, (const char *const[]){ "Content-Type: application/json", NULL }, json, &status);
  if (t) js_raw(t, NULL, "ok", ok, sizeof ok);
  if (status == 200 && !strcmp(ok, "true")) { say(""); return t; }
  if (t) js_text(t, NULL, "why", said, sizeof said);
  if (!said[0]) snprintf(said, sizeof said, "the app's service answered %d", status);
  say(said);
  free(t);
  return NULL;
}

int tvstore_save(const char *name, const void *bytes, size_t n) {
  static const char A[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  const unsigned char *b = bytes;
  char *json, *t;
  size_t k;
  if (n > MOST) { say("too big"); return 0; }
  if (!(json = malloc(n / 3 * 4 + 100))) return 0;
  k = (size_t)sprintf(json, "{\"do\":\"save\",\"name\":\"%.16s\",\"data\":\"", name);
  for (size_t i = 0; i < n; i += 3) {
    unsigned v = (unsigned)b[i] << 16 | (i + 1 < n ? (unsigned)b[i + 1] << 8 : 0) | (i + 2 < n ? b[i + 2] : 0);
    json[k++] = A[v >> 18];
    json[k++] = A[v >> 12 & 63];
    json[k++] = i + 1 < n ? A[v >> 6 & 63] : '=';
    json[k++] = i + 2 < n ? A[v & 63] : '=';
  }
  strcpy(json + k, "\"}");
  t = ask(json);
  free(json);
  free(t);
  return t != NULL;
}

char *tvstore_load(const char *name) {
  char json[80];
  if (name) snprintf(json, sizeof json, "{\"do\":\"load\",\"name\":\"%.16s\"}", name);
  else snprintf(json, sizeof json, "{\"do\":\"load\"}");
  return ask(json);
}

int tvstore_copy(const char **at, char name[17], unsigned char **bytes, size_t *n) {
  const char *p = *at, *end;
  // The first time `at` is the answer itself, then the end of the one before.
  p = *p == '{' ? js_array(p, NULL, "copies") : js_next(p);
  if (!p || *p != '{') return 0;
  end = js_end(p);
  *at = end;
  if (!js_text(p, end, "name", name, 17)) name[0] = 0;
  *bytes = js_bytes(p, end, "data", n);
  return 1;
}

int tvstore_forget(const char *name) {
  char json[80], *t;
  snprintf(json, sizeof json, "{\"do\":\"forget\",\"name\":\"%.16s\"}", name);
  t = ask(json);
  free(t);
  return t != NULL;
}
