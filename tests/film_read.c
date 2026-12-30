// See film_read.sh. Takes a film apart from its address and says what it finds, one line a
// piece, as ffprobe does.
//   film_read URL [RING] [SEEK_MS...]
#include "film_mkv.h"
#include "net.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <zlib.h>

static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec / 1e9; }

// Until the first keyframe of the picture at or past `from` (then its time), or the end.
static int walk(FilmMkv *m, int print, int64_t *firstKey) {
  FilmPiece p;
  int r, n = 0;
  const double t0 = now();
  while (1) {
    if (now() - t0 > 60) { printf("stuck\n"); return -3; }
    r = fm_next(m, &p);
    if (!r) { src_wait(m->src, 100); continue; }
    if (r < 0) break;
    n++;
    if (print) printf("%d|%lld|%zu|%d|%08lx\n", p.track, (long long)p.ns, p.n, p.key, crc32(0, p.data, (uInt)p.n));
    if (firstKey && p.track == 0 && p.key) { *firstKey = p.ns; return n; }
  }
  if (r == -2) { printf("failed: %d\n", src_failed(m->src)); return -2; }
  return n;
}

int main(int argc, char **argv) {
  static FilmMkv m;
  char why[128];
  if (argc < 2) return 2;
  net_prepare();
  FilmSrc *s = src_open(argv[1], NULL, argc > 2 ? (size_t)atol(argv[2]) : 32u << 20);
  if (!fm_open(&m, s, NULL, NULL, why, sizeof why)) { printf("no: %s\n", why); src_close(s); return 3; }
  fprintf(stderr, "%d tracks, %d keyframes, %.3f s\n", m.n, m.nCues, (double)m.durNs / 1e9);
  for (int i = 0; i < m.n; i++) {
    const FilmTrack *t = &m.t[i];
    fprintf(stderr, "#%d %d %s %s '%s' %dx%d %d ch %d Hz every %lld ns, %d private, dv %d.%d second %d%s\n", t->number, t->kind,
            t->codec, t->lang, t->name, t->width, t->height, t->channels, t->rate, (long long)t->everyNs, t->nPriv,
            t->dvProfile, t->dvCompat, t->dvSecond, t->packed ? " packed" : "");
  }
  int r = 0;
  if (argc < 4) { fm_seek(&m, 0); r = walk(&m, 1, NULL); }
  else for (int i = 3; i < argc; i++) {
    int64_t got = -1;
    const int64_t to = atoll(argv[i]) * 1000000, landed = fm_seek(&m, to);
    r = walk(&m, 0, &got);
    printf("%s landed %lld got %lld\n", argv[i], (long long)landed / 1000000, (long long)got / 1000000);
    if (r < 0) break;
  }
  fm_close(&m); src_close(s);
  return r < 0;
}
