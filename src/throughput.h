// SPEED TEST: the CALCULATION, without network, without SDL and without a file.
//
// The owner's request: "measure the speed of the streams and addons so I can state the
// maximum and optimal size of titles to play without stopping". The measurement itself
// (downloading a chunk from real sources and counting bytes per second) lives in
// net.c (net_measure_throughput) and in diagnostics.c; here stays only what turns
// the per-second samples into "up to 12 GB per 2 h movie", so that
// tests/throughput.sh can pin down the rule without a device.
//
// THE RULE, and why each number:
//   - OPTIMAL = p20 x 0.75. The p20 is the connection's typical "bad second": 80% of the
//     measured seconds were faster than it. A file whose average rate
//     fits in 75% of that plays without stopping even when the network drops to the
//     worst common stretch — the 25% headroom is what the bitrate peak of a
//     heavy scene (remux reaches 2x the average) eats before the buffer empties.
//   - MAXIMUM = median x 0.9. Fits the typical speed, but in the bad
//     stretches the buffer empties and the player may pause to load.
//   - GB = Mbps x seconds / 8 / 1000 (decimal GB, which is how addons and debrid
//     write the file size). 2 h movie = 7200 s; 45 min episode =
//     2700 s.
#ifndef NV_THROUGHPUT_H
#define NV_THROUGHPUT_H
#include <stddef.h>

// Samples per source (1 per second) and in total (3 sources).
#define THROUGHPUT_SEC_MAX     16
#define THROUGHPUT_SOURCES_MAX  3
#define THROUGHPUT_SAMPLES_MAX (THROUGHPUT_SEC_MAX * THROUGHPUT_SOURCES_MAX)

#define THROUGHPUT_MOVIE_S    7200   // 2 h
#define THROUGHPUT_EPISODE_S 2700   // 45 min

typedef struct {
  int n;            // amostras usadas
  int medianKbps;
  int p20Kbps;
  int greatKbps;    // p20 x 0,75
  int maxKbps;   // mediana x 0,9
} ThroughputSummary;

// Median and p20 (nearest position: the value at position ceil(0.2 n) of the
// sorted list) of the samples in kbps. A negative sample is ignored; zero
// COUNTS — a second with no byte at all is exactly the bad stretch the optimal
// needs to see. Returns 0 (and zeroes `r`) with no valid sample.
int throughput_summarize(const int *kbps, int n, ThroughputSummary *r);

// GB decimais de `kbps` sustentados por `segundos`.
double throughput_gb(int kbps, int seconds);

// "38" / "4,5" / "0,8": one decimal place below 10, integer from there up.
// `sep` is the language's decimal separator (',' or '.').
void throughput_fmt_mbps(char *dst, size_t n, int kbps, char sep);
void throughput_fmt_gb(char *dst, size_t n, double gb, char sep);

// A WARNING address and not a content one, the same criterion as the source
// check (streams.c) plus the error clips the player discards by duration:
// slate from AIOStreams/ElfHosted, downloading.mp4 from Debridio and the error-code
// clips from static.debridio.com. Measuring one of these would measure the warning
// server, not the source.
int throughput_url_notice(const char *url);

// "https://a.b:443" from "https://a.b:443/x?y" — the key of "different hosts".
// Only the scheme and the host; the path (where the debrid key goes) never leaves
// here. Returns 0 without "://".
int throughput_host(const char *url, char *dst, size_t n);

// One-line hint for the ideal rate, in Portuguese (the screen goes through i18n).
const char *throughput_hint(int greatKbps);

#endif
