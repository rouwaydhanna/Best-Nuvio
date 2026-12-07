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

static int falhas;
static void ok(int c, const char *o) {
  printf("  %-64s %s\n", o, c ? "ok" : "FAILED");
  if (!c) falhas++;
}

typedef struct { double ini[8]; int n[8], k; } Visto;
static void guarda(double ini, PgsQuadro *q, void *u) {
  Visto *v = u;
  if (v->k < 8) { v->ini[v->k] = ini; v->n[v->k] = q->n; v->k++; }
  imgsub_por(7, ini, -1.0, q);
  pgs_quadro_liberar(q);
}

// Counts opaque pixels of `rgba` close to (r,g,b).
static int conta(const ImgsubQuadro *f, int r, int g, int b) {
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
  Visto v = {{0}, {0}, 0};
  Pgs *d;
  if (argc < 2) { fprintf(stderr, "usage: %s sub.sup [out.ppm]\n", argv[0]); return 2; }
  a = fopen(argv[1], "rb");
  if (!a) return 2;
  fseek(a, 0, SEEK_END); n = ftell(a); rewind(a);
  sup = malloc((size_t)n);
  if (!sup || fread(sup, 1, (size_t)n, a) != (size_t)n) return 2;
  fclose(a);

  printf("[1] .sup split into display sets and decoded\n");
  d = pgs_novo();
  ok(pgs_decodificar_sup(d, sup, (size_t)n, guarda, &v) == 5, "5 display sets delivered");
  ok(v.k == 5 && v.ini[1] > 1.99 && v.ini[1] < 2.01 && v.ini[3] > 5.99 && v.ini[4] > 8.49,
     "start times 0, 2.0, 4.0, 6.0, 8.5 s (PTS / 90 kHz)");
  ok(v.n[0] == 0 && v.n[1] == 1 && v.n[2] == 0 && v.n[3] == 1 && v.n[4] == 0,
     "objects: clear, 1, clear, 1, clear");
  pgs_liberar(d);

  printf("\n[2] imgsub timeline\n");
  { ImgsubQuadro *f = imgsub_pegar(1.0);
    ok(!f || f->n == 0, "1.0 s: nothing on screen");
    imgsub_soltar(f);
    f = imgsub_pegar(3.0);
    ok(f && f->n == 1 && f->tela_w == 1920 && f->tela_h == 1080, "3.0 s: first line, 1920x1080 canvas");
    ok(f && f->obj[0].x == 510 && f->obj[0].y == 900 && f->obj[0].w == 900 && f->obj[0].h == 110,
       "object 900x110 at 510,900");
    ok(conta(f, 255, 255, 255) > 2000, "white fill (BT.709 palette)");
    ok(conta(f, 0, 0, 0) > 2000, "black outline");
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
    imgsub_soltar(f);
    f = imgsub_pegar(4.5);
    ok(!f || f->n == 0, "4.5 s: cleared by the empty composition");
    imgsub_soltar(f);
    f = imgsub_pegar(7.0);
    ok(f && f->n == 1 && conta(f, 255, 230, 0) > 1500, "7.0 s: second line, yellow");
    imgsub_soltar(f);
    f = imgsub_pegar(9.0);
    ok(!f || f->n == 0, "9.0 s: cleared");
    imgsub_soltar(f);
    ok(imgsub_dono_atual() == 7, "owner kept");
    { PgsQuadro so; Pgs *d2 = pgs_novo(); Visto w = {{0}, {0}, 0};
      // Only the epoch and the first line (sets 1-2 of the file): no clear yet.
      size_t corte = 0; int sets = 0;
      while (corte + 13 <= (size_t)n && sets < 2) {
        size_t len = (size_t)(sup[corte + 11] << 8 | sup[corte + 12]);
        if (sup[corte + 10] == 0x80) sets++;
        corte += 13 + len;
      }
      imgsub_limpar();
      pgs_decodificar_sup(d2, sup, corte, guarda, &w);
      pgs_liberar(d2);
      (void)so;
      f = imgsub_pegar(3.9);
      ok(f && f->n == 1, "last frame without a clear: 5 s by default");
      imgsub_soltar(f);
      f = imgsub_pegar(30.0);
      ok(!f, "... and gone after that");
      imgsub_soltar(f);
      imgsub_cobrir(7, 120.0);
      f = imgsub_pegar(30.0);
      ok(f && f->n == 1, "window covered to 120 s: still on screen at 30 s");
      imgsub_soltar(f);
      imgsub_limpar();
      d2 = pgs_novo();
      pgs_decodificar_sup(d2, sup, (size_t)n, guarda, &w);
      pgs_liberar(d2);
    }
  }

  printf("\n[3] overlapping window and owners\n");
  { Visto w = {{0}, {0}, 0};
    d = pgs_novo();
    pgs_decodificar_sup(d, sup, (size_t)n, guarda, &w);   // same window again
    pgs_liberar(d);
    ImgsubQuadro *f = imgsub_pegar(3.0);
    ok(f && f->n == 1, "re-fetched window replaces, still one frame at 3.0 s");
    imgsub_soltar(f);
    { PgsQuadro vazio; memset(&vazio, 0, sizeof vazio);
      imgsub_por(3, 3.0, -1.0, &vazio); }
    f = imgsub_pegar(3.0);
    ok(f && f->n == 1, "a frame from an older owner is dropped");
    imgsub_soltar(f);
    imgsub_limpar();
    f = imgsub_pegar(3.0);
    ok(!f && imgsub_dono_atual() == 0, "limpar empties the timeline");
  }

  printf("\n[4] garbage never decodes\n");
  { Visto w = {{0}, {0}, 0};
    d = pgs_novo();
    ok(pgs_decodificar_sup(d, sup + 1, (size_t)n - 1, guarda, &w) == 0, "out of sync: nothing");
    ok(pgs_decodificar_sup(d, sup, 200, guarda, &w) <= 1, "truncated: no partial frame");
    pgs_liberar(d);
    imgsub_limpar();
  }

  printf("\n[5] TV hides the image subtitles (LG lists text tracks only)\n");
  { MkvFaixa fx[5];
    int idx[4], tv[2], modo;
    memset(fx, 0, sizeof fx);
    fx[0].numero = 1; fx[0].tipo = 1;
    fx[1].numero = 2; fx[1].tipo = 17; strcpy(fx[1].codec, "S_HDMV/PGS");
    fx[2].numero = 3; fx[2].tipo = 17; strcpy(fx[2].codec, "S_TEXT/UTF8");
    fx[3].numero = 4; fx[3].tipo = 17; strcpy(fx[3].codec, "S_HDMV/PGS");
    fx[4].numero = 5; fx[4].tipo = 17; strcpy(fx[4].codec, "S_TEXT/ASS");
    tv[0] = 0; tv[1] = 1;   // renumbered among text tracks
    modo = mkv_casar_legendas(fx, 5, tv, 2, idx);
    ok(modo == MKV_CASA_SEM_IMAGEM && idx[0] == 2 && idx[1] == 4, "trackNum 0,1 -> SRT (3) and ASS (5)");
    tv[0] = 1; tv[1] = 3;   // file ordinals with the images skipped
    modo = mkv_casar_legendas(fx, 5, tv, 2, idx);
    ok(modo == MKV_CASA_SEM_IMAGEM && idx[0] == 2 && idx[1] == 4, "trackNum 1,3 -> same tracks");
    tv[0] = 0; tv[1] = 2;   // would point an ordinal at a PGS: refused
    modo = mkv_casar_legendas(fx, 5, tv, 2, idx);
    ok(modo != MKV_CASA_SEM_IMAGEM || (idx[0] != 1 && idx[1] != 3), "never matches a TV track to an image");
    ok(mkv_legenda_imagem(&fx[1]) && !mkv_legenda_imagem(&fx[2]), "mkv_legenda_imagem");
  }

  free(sup);
  printf("\n%s\n", falhas ? "FAILED" : "PASS");
  return falhas != 0;
}
