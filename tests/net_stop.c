// Ver tests/net_stop.sh.
#include "net.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static int port;
static unsigned long nowMs(void) {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (unsigned long)ts.tv_sec * 1000UL + (unsigned long)ts.tv_nsec / 1000000UL;
}
static char *ask_for(const char *path_str, int seconds, long *n, unsigned long *ms) {
  char u[160];
  unsigned long t0 = nowMs();
  char *r;
  snprintf(u, sizeof u, "http://127.0.0.1:%d%s", port, path_str);
  r = net_download_bin(u, seconds, n);
  *ms = nowMs() - t0;
  return r;
}
static int connections(void) {
  long n = 0;
  unsigned long ms;
  char *r = ask_for("/conexoes", 5, &n, &ms);
  int v = r ? atoi(r) : -1;
  free(r);
  return v;
}
static int failures;
static void check(int ok, const char *o_that, unsigned long ms) {
  printf("%s  %s (%lu ms)\n", ok ? "ok  " : "FALHOU", o_that, ms);
  if (!ok) failures++;
}

int main(int argc, char **argv) {
  long n = 0;
  unsigned long ms;
  char *r;
  int i, before, after;
  if (argc < 2) return 2;
  port = atoi(argv[1]);

  // D first: a burst on the same thread opens ONE connection (/conexoes also
  // goes through it). Without this the fix could "solve" it by turning off
  // reuse.
  before = connections();
  for (i = 0; i < 5; i++) {
    char c[40];
    snprintf(c, sizeof c, "/img/%d.jpg", i);
    r = ask_for(c, 5, &n, &ms);
    if (!r || n != 65536) { check(0, "burst: request failed", ms); return 1; }
    free(r);
  }
  after = connections();
  check(after == before, "D. burst of 5 requests on the same connection", 0);

  // A. Reused connection silently abandoned after being idle. The server
  // answers this request and freezes the connection; past the idle limit
  // (1 s in the test), the next request must go over a NEW connection. Before
  // the fix it went over the frozen one and waited the whole deadline (curl 28).
  r = ask_for("/img/a.jpg?congelar=1", 5, &n, &ms);
  free(r);
  usleep(1500 * 1000);
  r = ask_for("/img/a2.jpg", 4, &n, &ms);
  check(r && n == 65536 && ms < 2000,
           "A. reused and abandoned after idle: new connection, without waiting for the timeout", ms);
  free(r);

  // B. Body stalled in the middle with the connection open. Deadline of 8 s: the
  // "no progress" watchdog cuts at ~2.7 s and the second attempt, on a new
  // connection, receives the whole body. Before: 8 s and NULL.
  r = ask_for("/corte/b.jpg", 8, &n, &ms);
  check(r && n == 65536 && ms < 5000,
           "B. corpo parado no meio: corta cedo e repete em conexao nova", ms);
  free(r);

  // C. Server closes the idle one WITH FIN before the limit: libcurl notices
  // and opens another by itself, without waiting for anything.
  r = ask_for("/img/c.jpg?fechar=1", 5, &n, &ms);
  free(r);
  usleep(500 * 1000);
  r = ask_for("/img/c2.jpg", 4, &n, &ms);
  check(r && n == 65536 && ms < 1000, "C. idle closed with FIN: new connection right away", ms);
  free(r);

  // Cut by the ceiling (curl 23 on purpose) is not repeated: what came is enough.
  net_ceiling = 1000;
  r = ask_for("/img/teto.jpg", 5, &n, &ms);
  net_ceiling = 0;
  check(r && n == 1000, "byte ceiling: deliberate cut without a second try", ms);
  free(r);

  if (failures) { printf("net_stalled: %d failure(s)\n", failures); return 1; }
  printf("rede_parada: tudo ok\n");
  return 0;
}
