// LG's Developer Mode (devmode.c) with a pretend LG: when it is extended, what the row and
// the notice say, and that the token never reaches the log or a file.
#include "data.h"
#include "devmode.h"
#include <SDL2/SDL.h>
#include <assert.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define TOKEN "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef"

const char *i18n(const char *s) { return s; }

// --- the pretend LG ---
static long serverLeft;          // seconds; -1 = it knows no such session
static int offline, stubborn, asks, resets;
char *net_download(const char *url, int seconds) {
  char b[200];
  (void)seconds;
  assert(!strncmp(url, "https://developer.lge.com/secure/", 33) && strstr(url, "?sessionToken=" TOKEN));
  if (offline) return NULL;
  if (serverLeft < 0) return strdup("{\"result\":\"fail\",\"errorCode\":\"ERR_005\",\"errorMsg\":\"Check user session\"}");
  if (strstr(url, "ResetDevModeSession")) {
    resets++;
    if (stubborn) return strdup("{\"result\":\"fail\",\"errorCode\":\"ERR_001\",\"errorMsg\":\"busy\"}");
    serverLeft = 1000 * 3600L;
    return strdup("{\"result\":\"success\",\"errorCode\":\"200\",\"errorMsg\":\"GNL\"}");
  }
  asks++;
  snprintf(b, sizeof b, "{\"result\":\"success\",\"errorCode\":\"200\",\"errorMsg\":\"%ld:%02ld:%02ld\"}",
           serverLeft / 3600, serverLeft / 60 % 60, serverLeft % 60);
  return strdup(b);
}

static char dir[200], id[72], title[160], text[420];
static int notice(void) { return devmode_notice(id, sizeof id, title, sizeof title, text, sizeof text); }
static void token(const char *t) {
  char p[300]; FILE *f;
  snprintf(p, sizeof p, "%s/devmode_enabled", dir);
  if (!t) { unlink(p); return; }
  f = fopen(p, "w"); assert(f); fputs(t, f); fclose(f);
}
static void settle(void) { for (int i = 0; i < 700 && devmode_busy(); i++) usleep(10000); assert(!devmode_busy()); }
// A new start of the app, a day's check included.
static void start(void) { devmode_end(); devmode_start(); devmode_step(SDL_GetTicks() + 21000u); settle(); }
static void remember(long first, long asked, long left) {
  char t[200];
  snprintf(t, sizeof t, "first %ld\nasked %ld\nleft %ld\nextended 1\n", first, asked, left);
  data_write("devmode.txt", t);
}

int main(int argc, char **argv) {
  long now = (long)time(NULL), day = 86400;
  char *file, was[72];
  assert(argc == 2);
  snprintf(dir, sizeof dir, "%s", argv[1]);
  setenv("NV_DEVMODE_DIR", dir, 1);
  setenv("NUVIO_DADOS", dir, 1);
  data_start(NULL);

  assert(devmode_seconds("999:58:40") == 3599920 && devmode_seconds("0:00:09") == 9);
  assert(devmode_seconds("GNL") < 0 && devmode_seconds("") < 0 && devmode_seconds(NULL) < 0 &&
         devmode_seconds("1:60:00") < 0 && devmode_seconds("1:2:3x") < 0 && devmode_seconds("-1:00:00") < 0);

  // Not asked before its time, then once a day.
  token(TOKEN "\n"); serverLeft = 990 * 3600L;
  devmode_start(); devmode_step(SDL_GetTicks()); settle();
  assert(devmode_state() == DEVMODE_ASKING && !asks && !notice());
  devmode_step(SDL_GetTicks() + 21000u); settle();
  assert(devmode_state() == DEVMODE_KNOWN && asks == 1 && !resets && devmode_left() > 989 * 3600L);
  devmode_step(SDL_GetTicks() + 3600000u); settle(); assert(asks == 1);
  devmode_step(SDL_GetTicks() + 25u * 3600000u); settle(); assert(asks == 2 && !resets);

  // Short: extended, and nothing is said.
  serverLeft = 40 * 3600L; start();
  assert(resets == 1 && devmode_extended() == 1 && devmode_left() > 999 * 3600L && !notice());
  // Somebody asks for it: extended although there is plenty.
  assert(devmode_said() == -1 && devmode_extended_when());
  devmode_extend(); settle(); assert(resets == 2 && devmode_extended() == 1 && devmode_said() == 1);

  // It can't be extended, and there is plenty: nothing yet. With little: the notice, which
  // comes back under a new name as the days go.
  stubborn = 1; serverLeft = 20 * day; start();
  assert(devmode_extended() == 0 && !notice());
  serverLeft = 13 * day; start(); assert(notice() && strstr(title, "13 days")); strcpy(was, id);
  serverLeft = 12 * day; remember(now, now, 0); start(); assert(notice() && strstr(title, "12 days"));
  serverLeft = 5 * day; start(); assert(notice() && strcmp(id, was)); strcpy(was, id);
  serverLeft = 3600; start(); assert(notice() && strstr(title, "1 day") && !strstr(title, "days") && strcmp(id, was));
  stubborn = 0; devmode_extend(); settle(); assert(!notice() && devmode_extended() == 1);

  // An old number and no network: nobody is told until a second try failed, and then only
  // that it may be so, because something else may have extended it.
  offline = 1;
  remember(now - 60 * day, now - 50 * day, 1000 * 3600L); start();
  assert(devmode_state() == DEVMODE_KNOWN && !notice());
  devmode_step(SDL_GetTicks() + 61000u); settle();
  assert(notice() && strstr(title, "Check") && strstr(text, "may be nearly up"));
  remember(now - 60 * day, now - 35 * day, 1000 * 3600L); start(); devmode_step(SDL_GetTicks() + 61000u); settle();
  assert(notice() && strstr(title, "Check"));
  offline = 0; serverLeft = 700 * 3600L; devmode_step(SDL_GetTicks() + 31u * 60000u); settle();
  assert(!notice() && serverLeft == 1000 * 3600L);

  // LG knows no session: said at once, but only after it was asked twice.
  serverLeft = -1; start();
  assert(devmode_state() == DEVMODE_OVER && notice() && strstr(title, "ended") && !devmode_left());
  // ... and the next start doesn't repeat it before it has asked again.
  devmode_end(); devmode_start(); assert(devmode_state() == DEVMODE_ASKING && !notice());

  // The token can't be read: 1000 hours from the first start, and it says it is a guess.
  for (int k = 0; k < 3; k++) {
    token(k == 0 ? NULL : k == 1 ? "" : "not a token; at all, no");
    asks = 0;
    remember(now - 10 * day, 0, 0); start(); assert(devmode_state() == DEVMODE_GUESS && !notice() && !asks);
    remember(now - 30 * day, 0, 0); start(); assert(notice() && strstr(text, "unless something else"));
  }
  // A folder from before anybody counted: as old as the installation's own name.
  data_erase("devmode.txt"); data_write("cliente.txt", "x\n");
  { char p[300]; struct timespec t[2] = { { now - 39 * day, 0 }, { now - 39 * day, 0 } };
    snprintf(p, sizeof p, "%s/cliente.txt", dir); assert(!utimensat(AT_FDCWD, p, t, 0)); }
  start(); assert(notice() && devmode_left() < 3 * day && devmode_left() > day);

  file = data_read("devmode.txt"); assert(file && !strstr(file, "0123456789abcdef")); free(file);
  puts("devmode: ok");
  return 0;
}
