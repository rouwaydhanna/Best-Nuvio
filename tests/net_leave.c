// LEAVING WHILE THE NETWORK IS BUSY (Roro's crash report of 26/12/2026).
//
// Coming back from main() runs exit(), and with it OpenSSL's own clean-up, while
// the app's network threads are still at work. One that opened a connection in
// that instant found OpenSSL's random generator without its lock, and the app
// died on its way out (SIGSEGV in RAND_status).
//
// The parent leaves many times over, each in a child of its own: eight threads
// that open one TLS connection after another, and in the middle of it the child
// goes. "exit" as argument leaves the old way, to see the crash come back.
//
//   bash tests/net_leave.sh          (bash tests/net_leave.sh exit: the old way)
#include "net.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

static char url[80];
static void *busy(void *u) {
  (void)u;
  for (;;) free(net_download(url, 5));
  return NULL;
}
int main(int argc, char **argv) {
  int old = argc > 3 && !strcmp(argv[3], "exit"), rounds = 60, died = 0, wrong = 0;
  if (argc < 3) return 2;
  // argv[2]: where each child says goodbye, to see that what was printed arrives.
  snprintf(url, sizeof url, "https://127.0.0.1:%s/", argv[1]);
  setenv("NUVIO_REDE_REUSO", "0", 1);   // every request opens its own connection
  for (int i = 0; i < rounds; i++) {
    pid_t p = fork();
    int st = 0;
    if (!p) {
      pthread_t t;
      if (!freopen(argv[2], "w", stdout)) _exit(9);
      net_prepare();
      for (int k = 0; k < 8; k++) pthread_create(&t, NULL, busy, NULL);
      usleep(60000 + (unsigned)i * 700);
      printf("end\n");
      if (old) return 0;
      net_leave();
    }
    waitpid(p, &st, 0);
    if (WIFSIGNALED(st)) died++;
    else {
      char all[4096] = "", *e; size_t n = 0;
      FILE *f = fopen(argv[2], "r");
      if (f) { n = fread(all, 1, sizeof all - 1, f); fclose(f); }
      all[n] = 0; e = strstr(all, "end\n");
      if (WEXITSTATUS(st) || !e) wrong++;
    }
  }
  printf("%s: %d of %d departures crashed, %d without a clean goodbye\n", died || wrong ? "FAILED" : "ok", died, rounds, wrong);
  return died || wrong;
}
