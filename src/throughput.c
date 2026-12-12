// Ver throughput.h. Aritmetica pura: tests/throughput.sh compila isto sozinho.
#include "throughput.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int smaller(const void *a, const void *b) {
  int x = *(const int *)a, y = *(const int *)b;
  return x < y ? -1 : x > y;
}

int throughput_summarize(const int *kbps, int n, ThroughputSummary *r) {
  int v[THROUGHPUT_SAMPLES_MAX], m = 0, i, k;
  if (r) memset(r, 0, sizeof *r);
  if (!kbps || !r) return 0;
  for (i = 0; i < n && m < THROUGHPUT_SAMPLES_MAX; i++)
    if (kbps[i] >= 0) v[m++] = kbps[i];
  if (!m) return 0;
  qsort(v, (size_t)m, sizeof v[0], smaller);
  r->n = m;
  r->medianKbps = (m & 1) ? v[m / 2] : (int)(((long)v[m / 2 - 1] + v[m / 2] + 1) / 2);
  // Nearest position: ceil(0.2 m) - 1, as an integer. With 5 samples it is
  // the 1st; with 24, the 5th — never the absolute minimum of a large sample, which is
  // an isolated second and not the typical "bad stretch".
  k = (m * 20 + 99) / 100 - 1;
  if (k < 0) k = 0;
  r->p20Kbps = v[k];
  r->greatKbps = (int)(((long)r->p20Kbps * 75 + 50) / 100);
  r->maxKbps = (int)(((long)r->medianKbps * 90 + 50) / 100);
  return 1;
}

double throughput_gb(int kbps, int seconds) {
  if (kbps <= 0 || seconds <= 0) return 0.0;
  // kbps / 1000 = Mbps; Mbps x s / 8 = MB; / 1000 = GB.
  return (double)kbps * (double)seconds / 8.0 / 1000000.0;
}

static void fmtOneMatch(char *dst, size_t n, double x, char sep) {
  char *p;
  if (!dst || !n) return;
  if (x < 0) x = 0;
  if (x < 9.95) snprintf(dst, n, "%.1f", x);
  else snprintf(dst, n, "%.0f", x);
  p = strchr(dst, '.');
  if (p) *p = sep;
}

void throughput_fmt_mbps(char *dst, size_t n, int kbps, char sep) {
  fmtOneMatch(dst, n, (double)kbps / 1000.0, sep);
}

void throughput_fmt_gb(char *dst, size_t n, double gb, char sep) {
  fmtOneMatch(dst, n, gb, sep);
}

int throughput_url_notice(const char *u) {
  if (!u) return 0;
  return strstr(u, "downloading.mp4") || strstr(u, "/slate") ||
         strstr(u, "slate.mp4") || strstr(u, "slate.m3u8") ||
         strstr(u, "slate.elfhosted.com") || strstr(u, "static.debridio.com") ? 1 : 0;
}

int throughput_host(const char *u, char *h, size_t n) {
  const char *p = u ? strstr(u, "://") : NULL;
  size_t k;
  if (h && n) h[0] = 0;
  if (!p || !h || n == 0) return 0;
  k = (size_t)(p + 3 - u) + strcspn(p + 3, "/?#");
  if (k >= n) k = n - 1;
  memcpy(h, u, k);
  h[k] = 0;
  return 1;
}

// Steps by the typical AVERAGE bitrate of each file type (what a 2 h
// movie takes up divided by its duration): 4K remux 50-60 Mbps, 1080p remux
// 25-30, 4K WEB-DL 15-25, 1080p WEB-DL 5-10. The step uses the OPTIMAL, which already
// has the headroom for scene peaks.
const char *throughput_hint(int greatKbps) {
  if (greatKbps >= 60000) return "4K remux should play without stopping.";
  if (greatKbps >= 30000) return "4K WEB-DL and 1080p remux play smoothly; 4K remux may pause.";
  if (greatKbps >= 15000) return "Light 4K WEB-DL or 1080p; avoid remux.";
  if (greatKbps >= 6000) return "Prefer 1080p WEB-DL; 4K may pause.";
  return "Prefer 720p or light 1080p.";
}
