// PGS (Blu-ray image subtitles): .sup -> display sets -> RGBA frames ->
// imgsub timeline, plus subtitle matching when the TV hides image tracks.
// The .sup comes from tests/pgs_fixture.py (see tests/pgs.sh):
//   0.0 empty epoch, 2.0 "FIRST PGS LINE" white, 4.0 clear,
//   6.0 "SECOND LINE" yellow, 8.5 clear. Canvas 1920x1080, object 900x110 at 510,900.
#include "../src/pgs.h"
#include "../src/imgsub.h"
#include "../src/mkv.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;
static void ok(int c, const char *o) {
  printf("  %-64s %s\n", o, c ? "ok" : "FAILED");
  if (!c) failures++;
}

typedef struct { double ini[8]; int n[8], k; } Watched;
static void keeps(double ini, PgsFrame *q, void *u) {
  Watched *v = u;
  if (v->k < 8) { v->ini[v->k] = ini; v->n[v->k] = q->n; v->k++; }
  imgsub_by(7, ini, -1.0, q);
  pgs_frame_free(q);
}

// Counts opaque pixels of `rgba` close to (r,g,b).
static int account(const ImgsubFrame *f, int r, int g, int b) {
  int i, n = 0;
  if (!f || f->n < 1) return 0;
  for (i = 0; i < f->obj[0].w * f->obj[0].h; i++) {
    const unsigned char *p = f->obj[0].rgba + 4 * i;
    if (p[3] > 200 && abs(p[0] - r) < 24 && abs(p[1] - g) < 24 && abs(p[2] - b) < 40) n++;
  }
  return n;
}

int main(int argc, char **argv) {
  FILE *a;
  long n;
  unsigned char *sup;
  Watched v = {{0}, {0}, 0};
  Pgs *d;
  if (argc < 2) { fprintf(stderr, "usage: %s sub.sup [out.ppm]\n", argv[0]); return 2; }
  a = fopen(argv[1], "rb");
  if (!a) return 2;
  fseek(a, 0, SEEK_END); n = ftell(a); rewind(a);
  sup = malloc((size_t)n);
  if (!sup || fread(sup, 1, (size_t)n, a) != (size_t)n) return 2;
  fclose(a);

  printf("[1] .sup split into display sets and decoded\n");
  d = pgs_new();
  ok(pgs_decode_sup(d, sup, (size_t)n, keeps, &v) == 5, "5 display sets delivered");
  ok(v.k == 5 && v.ini[1] > 1.99 && v.ini[1] < 2.01 && v.ini[3] > 5.99 && v.ini[4] > 8.49,
     "start times 0, 2.0, 4.0, 6.0, 8.5 s (PTS / 90 kHz)");
  ok(v.n[0] == 0 && v.n[1] == 1 && v.n[2] == 0 && v.n[3] == 1 && v.n[4] == 0,
     "objects: clear, 1, clear, 1, clear");
  pgs_free(d);

  printf("\n[2] imgsub timeline\n");
  { ImgsubFrame *f = imgsub_take(1.0);
    ok(!f || f->n == 0, "1.0 s: nothing on screen");
    imgsub_release(f);
    f = imgsub_take(3.0);
    ok(f && f->n == 1 && f->screen_w == 1920 && f->screen_h == 1080, "3.0 s: first line, 1920x1080 canvas");
    ok(f && f->obj[0].x == 510 && f->obj[0].y == 900 && f->obj[0].w == 900 && f->obj[0].h == 110,
       "object 900x110 at 510,900");
    ok(account(f, 255, 255, 255) > 2000, "white fill (BT.709 palette)");
    ok(account(f, 0, 0, 0) > 2000, "black outline");
    if (f && argc > 2) {   // the first line as a picture, for eyes
      FILE *o = fopen(argv[2], "wb");
      int i;
      fprintf(o, "P6 %d %d 255\n", f->obj[0].w, f->obj[0].h);
      for (i = 0; i < f->obj[0].w * f->obj[0].h; i++) {
        const unsigned char *p = f->obj[0].rgba + 4 * i;
        int k;
        for (k = 0; k < 3; k++) fputc((p[k] * p[3] + 90 * (255 - p[3])) / 255, o);
      }
      fclose(o);
    }
    imgsub_release(f);
    f = imgsub_take(4.5);
    ok(!f || f->n == 0, "4.5 s: cleared by the empty composition");
    imgsub_release(f);
    f = imgsub_take(7.0);
    ok(f && f->n == 1 && account(f, 255, 230, 0) > 1500, "7.0 s: second line, yellow");
    imgsub_release(f);
    f = imgsub_take(9.0);
    ok(!f || f->n == 0, "9.0 s: cleared");
    imgsub_release(f);
    ok(imgsub_owner_current() == 7, "owner kept");
    { PgsFrame so; Pgs *d2 = pgs_new(); Watched w = {{0}, {0}, 0};
      // Only the epoch and the first line (sets 1-2 of the file): no clear yet.
      size_t cut = 0; int sets = 0;
      while (cut + 13 <= (size_t)n && sets < 2) {
        size_t len = (size_t)(sup[cut + 11] << 8 | sup[cut + 12]);
        if (sup[cut + 10] == 0x80) sets++;
        cut += 13 + len;
      }
      imgsub_clear();
      pgs_decode_sup(d2, sup, cut, keeps, &w);
      pgs_free(d2);
      (void)so;
      f = imgsub_take(3.9);
      ok(f && f->n == 1, "last frame without a clear: 5 s by default");
      imgsub_release(f);
      f = imgsub_take(30.0);
      ok(!f, "... and gone after that");
      imgsub_release(f);
      imgsub_cover(7, 120.0);
      f = imgsub_take(30.0);
      ok(f && f->n == 1, "window covered to 120 s: still on screen at 30 s");
      imgsub_release(f);
      imgsub_clear();
      d2 = pgs_new();
      pgs_decode_sup(d2, sup, (size_t)n, keeps, &w);
      pgs_free(d2);
    }
  }

  printf("\n[3] overlapping window and owners\n");
  { Watched w = {{0}, {0}, 0};
    d = pgs_new();
    pgs_decode_sup(d, sup, (size_t)n, keeps, &w);   // same window again
    pgs_free(d);
    ImgsubFrame *f = imgsub_take(3.0);
    ok(f && f->n == 1, "re-fetched window replaces, still one frame at 3.0 s");
    imgsub_release(f);
    { PgsFrame empty; memset(&empty, 0, sizeof empty);
      imgsub_by(3, 3.0, -1.0, &empty); }
    f = imgsub_take(3.0);
    ok(f && f->n == 1, "a frame from an older owner is dropped");
    imgsub_release(f);
    imgsub_clear();
    f = imgsub_take(3.0);
    ok(!f && imgsub_owner_current() == 0, "limpar empties the timeline");
  }

  printf("\n[4] garbage never decodes\n");
  { Watched w = {{0}, {0}, 0};
    d = pgs_new();
    ok(pgs_decode_sup(d, sup + 1, (size_t)n - 1, keeps, &w) == 0, "out of sync: nothing");
    ok(pgs_decode_sup(d, sup, 200, keeps, &w) <= 1, "truncated: no partial frame");
    pgs_free(d);
    imgsub_clear();
  }

  printf("\n[5] TV hides the image subtitles (LG lists text tracks only)\n");
  { MkvTrack fx[5];
    int idx[4], tv[2], mode;
    memset(fx, 0, sizeof fx);
    fx[0].number = 1; fx[0].kind = 1;
    fx[1].number = 2; fx[1].kind = 17; strcpy(fx[1].codec, "S_HDMV/PGS");
    fx[2].number = 3; fx[2].kind = 17; strcpy(fx[2].codec, "S_TEXT/UTF8");
    fx[3].number = 4; fx[3].kind = 17; strcpy(fx[3].codec, "S_HDMV/PGS");
    fx[4].number = 5; fx[4].kind = 17; strcpy(fx[4].codec, "S_TEXT/ASS");
    tv[0] = 0; tv[1] = 1;   // renumbered among text tracks
    mode = mkv_match_subtitles(fx, 5, tv, 2, idx);
    ok(mode == MKV_MATCH_NO_IMAGE && idx[0] == 2 && idx[1] == 4, "trackNum 0,1 -> SRT (3) and ASS (5)");
    tv[0] = 1; tv[1] = 3;   // file ordinals with the images skipped
    mode = mkv_match_subtitles(fx, 5, tv, 2, idx);
    ok(mode == MKV_MATCH_NO_IMAGE && idx[0] == 2 && idx[1] == 4, "trackNum 1,3 -> same tracks");
    tv[0] = 0; tv[1] = 2;   // would point an ordinal at a PGS: refused
    mode = mkv_match_subtitles(fx, 5, tv, 2, idx);
    ok(mode != MKV_MATCH_NO_IMAGE || (idx[0] != 1 && idx[1] != 3), "never matches a TV track to an image");
    ok(mkv_subtitle_image(&fx[1]) && !mkv_subtitle_image(&fx[2]), "mkv_legenda_imagem");
  }

  free(sup);
  printf("\n%s\n", failures ? "FAILED" : "PASS");
  return failures != 0;
}
