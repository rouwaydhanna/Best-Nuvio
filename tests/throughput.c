// See tests/throughput.sh. Without an argument: only the computation (throughput.c). With
// the local server's port: also net_measure_throughput against it.
#include "throughput.h"
#include "net.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static int failures;
static void check(int ok, const char *o_that) {
  printf("%s  %s\n", ok ? "ok  " : "FALHOU", o_that);
  if (!ok) failures++;
}

static void account(void) {
  ThroughputSummary r;
  char s[32];
  { static const int a[5] = { 50, 10, 40, 20, 30 };
    check(throughput_summarize(a, 5, &r) && r.n == 5 && r.medianKbps == 30 && r.p20Kbps == 10 &&
             r.greatKbps == 8 && r.maxKbps == 27,
             "impar: mediana 30, p20 10, otimo = p20 x 0,75, maximo = mediana x 0,9"); }
  { static const int a[4] = { 4000, 1000, 3000, 2000 };
    check(throughput_summarize(a, 4, &r) && r.medianKbps == 2500 && r.p20Kbps == 1000,
             "pair: median is the average of the two middle ones"); }
  { int a[24], i;
    for (i = 0; i < 24; i++) a[i] = (i + 1) * 1000;   // 1000..24000
    throughput_summarize(a, 24, &r);
    check(r.p20Kbps == 5000 && r.medianKbps == 12500,
             "24 samples: p20 is the 5th (ceil(0.2 n)), not the minimum"); }
  { static const int a[6] = { -1, 0, 30000, 30000, 30000, -5 };
    check(throughput_summarize(a, 6, &r) && r.n == 4 && r.p20Kbps == 0 && r.greatKbps == 0 &&
             r.medianKbps == 30000,
             "negative stays out; a STILL second (0) counts as a bad stretch"); }
  check(!throughput_summarize(NULL, 0, &r) && r.n == 0 && r.greatKbps == 0, "no sample: 0 and nothing invented");

  check(throughput_gb(40000, THROUGHPUT_MOVIE_S) > 35.99 && throughput_gb(40000, THROUGHPUT_MOVIE_S) < 36.01,
           "40 Mbps x 2 h = 36 GB (Mbps x s / 8 / 1000)");
  check(throughput_gb(13334, THROUGHPUT_EPISODE_S) > 4.49 && throughput_gb(13334, THROUGHPUT_EPISODE_S) < 4.51,
           "13,3 Mbps x 45 min = 4,5 GB");
  throughput_fmt_gb(s, sizeof s, 36.0, ','); check(!strcmp(s, "36"), "36 GB without a decimal");
  throughput_fmt_gb(s, sizeof s, 4.5, ','); check(!strcmp(s, "4,5"), "4,5 GB with a comma in Portuguese");
  throughput_fmt_gb(s, sizeof s, 4.5, '.'); check(!strcmp(s, "4.5"), "4.5 GB with a period in English");
  throughput_fmt_gb(s, sizeof s, 9.97, ','); check(!strcmp(s, "10"), "9.97 rounds to 10, not 10.0");
  throughput_fmt_mbps(s, sizeof s, 38400, ','); check(!strcmp(s, "38"), "38,4 Mbps vira 38");
  throughput_fmt_mbps(s, sizeof s, 820, ','); check(!strcmp(s, "0,8"), "820 kbps vira 0,8 Mbps");

  check(throughput_url_notice("https://slate.elfhosted.com/x.mp4") &&
           throughput_url_notice("https://static.debridio.com/scraperV2/500.mp4") &&
           throughput_url_notice("https://a.b/c/downloading.mp4") &&
           throughput_url_notice("https://aio.x/static/slate.mp4") &&
           !throughput_url_notice("https://cdn.real-debrid.com/d/ABC/filme.mkv"),
           "notice links stay out; the CDN one doesn't");
  throughput_host("https://cdn.x.com:8443/d/CHAVE-SECRETA/filme.mkv?t=1", s, sizeof s);
  check(!strcmp(s, "https://cdn.x.com:8443") && !strstr(s, "CHAVE"),
           "host = scheme + host + port; the path key doesn't go out");
  check(!throughput_host("sem-esquema", s, sizeof s) && !s[0], "sem :// nao ha host");
  check(strstr(throughput_hint(90000), "4K remux") && strstr(throughput_hint(35000), "1080p remux") &&
           strstr(throughput_hint(5000), "720p"), "dica por degrau de bitrate");
}

// ---------------------------------------------------------------- rede
static int port;
static volatile int cancel;
static unsigned long nowMs(void) {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (unsigned long)ts.tv_sec * 1000UL + (unsigned long)ts.tv_nsec / 1000000UL;
}
static int measure(const char *path_str, int sec, long ini, int *kbps, NetThroughput *r,
                 char *final, unsigned nf, unsigned long *ms) {
  char u[160];
  unsigned long t0 = nowMs();
  int n;
  snprintf(u, sizeof u, "http://127.0.0.1:%d%s", port, path_str);
  n = net_measure_throughput(u, NULL, sec, ini, 0, &cancel, kbps, THROUGHPUT_SEC_MAX, r, final, nf);
  *ms = nowMs() - t0;
  return n;
}
static void *cancelAfter(void *u) {
  (void)u;
  usleep(1200 * 1000);
  cancel = 1;
  return NULL;
}

static void net(void) {
  int kbps[THROUGHPUT_SEC_MAX], n, i;
  NetThroughput r;
  ThroughputSummary s;
  char end_pos[256];
  unsigned long ms;

  // /lento: 1 MB/s = 8000 kbps, with Range. 3 s window.
  n = measure("/lento", 3, 5L * 1024 * 1024, kbps, &r, end_pos, sizeof end_pos, &ms);
  throughput_summarize(kbps, n, &s);
  printf("      /lento: %d amostras, mediana %d kbps, HTTP %d, %lld bytes, %lu ms\n",
         n, s.medianKbps, r.status, r.bytes, ms);
  check(n == 3 && r.status == 206 && s.medianKbps > 6000 && s.medianKbps < 10000,
           "servidor a 1 MiB/s: 3 amostras de ~8400 kbps, Range 206");
  check(ms < 5000, "a janela conta do primeiro byte e fecha em ~3 s");

  // Redirect: the final one goes out to the caller (and is the dedup's host).
  n = measure("/redir", 2, 0, kbps, &r, end_pos, sizeof end_pos, &ms);
  check(n == 2 && strstr(end_pos, "/lento") != NULL, "segue o 302 e devolve o endereco final");

  // Stalled body: 64 KB and silence. The window closes through the watchdog, with zeros.
  n = measure("/parado", 3, 0, kbps, &r, end_pos, sizeof end_pos, &ms);
  { int zeros = 0;
    for (i = 0; i < n; i++) if (kbps[i] == 0) zeros++;
    check(n == 3 && zeros >= 2 && ms < 6000,
             "corpo parado: a janela fecha no prazo e os segundos vazios valem 0"); }

  n = measure("/proibido", 3, 0, kbps, &r, end_pos, sizeof end_pos, &ms);
  check(n == 0 && r.status == 403, "403: no sample, the status goes to the caller");

  n = measure("/lento", 3, 1100L * 1024 * 1024, kbps, &r, end_pos, sizeof end_pos, &ms);
  check(n == 0 && r.status == 416, "Range past the end: 416, no sample (the caller asks from 0)");

  n = measure("/curto", 3, 0, kbps, &r, end_pos, sizeof end_pos, &ms);
  check(n == 1 && r.bytes == 200000 && kbps[0] > 0,
           "file smaller than 1 s of body: one sample at the average rate");

  { pthread_t t;
    cancel = 0;
    pthread_create(&t, NULL, cancelAfter, NULL);
    n = measure("/lento", 8, 0, kbps, &r, end_pos, sizeof end_pos, &ms);
    pthread_join(t, NULL);
    check(r.cancelled && n == 0 && ms < 3500, "canceling in the middle cuts at ~1 s, without a number");
    cancel = 0; }

  { char u[160];
    snprintf(u, sizeof u, "http://127.0.0.1:%d/nada", port == 1 ? 2 : 1);
    n = net_measure_throughput(u, NULL, 2, 0, 0, NULL, kbps, THROUGHPUT_SEC_MAX, &r, NULL, 0);
    check(n == 0 && r.status == 0 && r.error != 0, "no server: status 0 and the libcurl code"); }
}

int main(int argc, char **argv) {
  account();
  if (argc > 1) {
    port = atoi(argv[1]);
    net();
  }
  if (failures) { printf("%d failure(s)\n", failures); return 1; }
  return 0;
}
