// Ver tests/net_reuse.sh.
#include "net.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int port;
static int connections(void) {
  char u[80];
  char *r;
  int n;
  snprintf(u, sizeof u, "http://127.0.0.1:%d/conexoes", port);
  r = net_download(u, 5);
  n = r ? atoi(r) : -1;
  free(r);
  return n;
}
static void *otherThread(void *arg) {
  char u[80];
  int i;
  for (i = 0; i < 3; i++) {
    char *r;
    snprintf(u, sizeof u, "http://127.0.0.1:%d/f2/%d", port, i);
    r = net_download(u, 5);
    if (!r) *(int *)arg = 1;
    free(r);
  }
  return NULL;
}
int main(int argc, char **argv) {
  char u[80];
  int i, before, after, error = 0;
  pthread_t f;
  if (argc < 2) return 2;
  port = atoi(argv[1]);
  before = connections();
  for (i = 0; i < 6; i++) {
    char *r;
    snprintf(u, sizeof u, "http://127.0.0.1:%d/img/%d.jpg", port, i);
    r = net_download(u, 5);
    if (!r || strlen(r) != 2048) { printf("FAILED: request %d\n", i); return 1; }
    free(r);
  }
  after = connections();
  if (before != 1 || after != 1) {
    printf("FAILED: seven requests on the same thread opened %d connection(s) (expected 1)\n", after);
    return 1;
  }
  printf("ok  seven requests on the same thread, one connection\n");
  pthread_create(&f, NULL, otherThread, &error);
  pthread_join(f, NULL);
  after = connections();
  if (error || after != 2) {
    printf("FAILED: the second thread should open its own connection (total %d, expected 2)\n", after);
    return 1;
  }
  printf("ok  another thread, another connection (handle isn't shared)\n");
  printf("rede_reuso: tudo ok\n");
  return 0;
}
