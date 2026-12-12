// ASS in the VIDEO AREA, not on the screen (25/09/2026). The real
// src/ass_render.c, Homebrew's libass and a fake GL (tests/ass_pisca_gl.h); the test's
// gfx_rect stores the box of everything that was drawn.
//  [1] 4:3 pillarbox: sign \an7\pos(64,48) falls INSIDE the image (x >= 240).
//      Before, with the fixed 1920x1080 frame, it fell at x=195, in the black bar.
//  [2] 2.39:1 letterbox: the same sign falls below the top of the image (y >= 140).
//  [3] a layout change with the video PAUSED (same instant) moves the subtitle.
//  [4] font scale 1.5 makes the line ~1.5x wider, same center.
#include "../src/ass_render.h"
#include "../src/gfx.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

void test_glGenTextures(GLsizei n, GLuint *t) { static GLuint next = 1; int i; for (i = 0; i < n; i++) t[i] = next++; }
void test_glDeleteTextures(GLsizei n, const GLuint *t) { (void)n; (void)t; }
void test_glBindTexture(GLenum a, GLuint t) { (void)a; (void)t; }
void test_glTexImage2D(GLenum a, GLint b, GLint c, GLsizei w, GLsizei h, GLint d, GLenum e, GLenum f, const void *p) {
  (void)a; (void)b; (void)c; (void)w; (void)h; (void)d; (void)e; (void)f; (void)p; }
void test_glTexParameteri(GLenum a, GLenum b, GLint c) { (void)a; (void)b; (void)c; }
float gfx_tex_aspect_current;
void gfx_tex_forget(GLuint tex) { (void)tex; }

static float cx0, cy0, cx1, cy1;
static int drawings;
void gfx_rect(GfxRect r, GLuint tex, GfxMode mode, float focus, float radius, float border,
              float borderA, float cr, float cg, float cb, float a) {
  (void)tex; (void)mode; (void)focus; (void)radius; (void)border; (void)borderA;
  (void)cr; (void)cg; (void)cb; (void)a;
  if (!drawings++) { cx0 = r.x; cy0 = r.y; cx1 = r.x + r.w; cy1 = r.y + r.h; return; }
  if (r.x < cx0) cx0 = r.x;
  if (r.y < cy0) cy0 = r.y;
  if (r.x + r.w > cx1) cx1 = r.x + r.w;
  if (r.y + r.h > cy1) cy1 = r.y + r.h;
}

static int failures;
static void ok(int c, const char *o) { printf("%s %s\n", c ? "ok   " : "FALHA", o); if (!c) failures++; }

#define CAB(rx, ry) "[Script Info]\nScriptType: v4.00+\nPlayResX: " #rx "\nPlayResY: " #ry "\nScaledBorderAndShadow: yes\n\n" \
  "[V4+ Styles]\nFormat: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding\n" \
  "Style: Default,Inter Display,36,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,0,0,2,10,10,20,1\n\n" \
  "[Events]\nFormat: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\n"
static const char *DOC43 = CAB(640, 480)
  "Dialogue: 0,0:00:01.00,0:00:03.00,Default,,0,0,0,,{\\an7\\pos(64,48)}PLACA\n"
  "Dialogue: 0,0:00:05.00,0:00:07.00,Default,,0,0,0,,Fala comum de teste\n";
static const char *DOC239 = CAB(1920, 800)
  "Dialogue: 0,0:00:01.00,0:00:03.00,Default,,0,0,0,,{\\an7\\pos(192,80)}PLACA\n";

static char *read_in(const char *c, size_t *n) {
  FILE *f = fopen(c, "rb"); char *b; long t;
  if (!f) return NULL;
  fseek(f, 0, SEEK_END); t = ftell(f); fseek(f, 0, SEEK_SET);
  b = malloc((size_t)t); if (b && fread(b, 1, (size_t)t, f) != (size_t)t) { free(b); b = NULL; }
  fclose(f); *n = (size_t)t; return b;
}

/* Draws at 60 Hz until the box stabilizes at `t` (the worker is asynchronous). */
static int box(double t) {
  int k, n = 0;
  float px0 = -1, py0 = -1;
  for (k = 0; k < 60; k++) {
    drawings = 0;
    n = ass_render_draw(t, 0, 1.0f, 0, 0, 1920, 1080);
    if (n > 0 && k > 3 && fabsf(cx0 - px0) < 0.5f && fabsf(cy0 - py0) < 0.5f) break;
    if (n > 0) { px0 = cx0; py0 = cy0; }
    usleep(16667);
  }
  return n;
}

int main(void) {
  size_t tf; char *source2 = read_in("deploy/app/fonts/InterDisplay-Regular.ttf", &tf);
  unsigned g = 11;
  float larg1, center1;
  if (!source2) { printf("font missing\n"); return 2; }
  ass_render_gen(g); ass_render_clear_sources();
  ass_render_add_source("InterDisplay-Regular.ttf", source2, tf);

  printf("[1] 4:3 na tela 16:9: video em x 240..1680\n");
  ok(ass_render_load(DOC43, strlen(DOC43), g) == 1, "documento 4:3 carregado");
  ass_render_set_layout(240, 0, 1440, 1080, 640, 480, 1.0);
  ok(box(2.0) > 0, "placa desenhada");
  printf("    placa em x %.0f..%.0f y %.0f..%.0f\n", cx0, cx1, cy0, cy1);
  ok(cx0 >= 240.0f, "sign inside the image (before: x=195, in the black bar)");
  ok(fabsf(cx0 - (240.0f + 1440.0f * 0.1f)) < 24.0f, "sign at ~10% of the VIDEO width");

  printf("[3] video parado em 2,0 s, layout muda para tela inteira\n");
  { float before = cx0;
    ass_render_set_layout(0, 0, 1920, 1080, 1920, 1080, 1.0);
    box(2.0);
    printf("    sign from x %.0f to x %.0f\n", before, cx0);
    ok(fabsf(cx0 - before) > 50.0f, "subtitle followed the layout without the clock moving"); }

  printf("[4] escala de fonte\n");
  ass_render_set_layout(240, 0, 1440, 1080, 640, 480, 1.0);
  ok(box(6.0) > 0, "fala desenhada em escala 1,0");
  larg1 = cx1 - cx0; center1 = (cx0 + cx1) * 0.5f;
  ass_render_set_layout(240, 0, 1440, 1080, 640, 480, 1.5);
  box(6.0);
  printf("    largura %.0f -> %.0f (x%.2f), centro %.0f -> %.0f\n",
         larg1, cx1 - cx0, (cx1 - cx0) / larg1, center1, (cx0 + cx1) * 0.5f);
  ok((cx1 - cx0) / larg1 > 1.35f && (cx1 - cx0) / larg1 < 1.65f, "scale 1.5 makes the line ~1.5x wider");
  ok(fabsf((cx0 + cx1) * 0.5f - center1) < 8.0f, "a fala continua centrada no video");

  printf("[2] 2.39:1: video em y 140..940\n");
  ass_render_gen(++g);
  ok(ass_render_load(DOC239, strlen(DOC239), g) == 1, "documento 2.39 carregado");
  ass_render_set_layout(0, 140, 1920, 800, 1920, 800, 1.0);
  ok(box(2.0) > 0, "placa desenhada");
  printf("    placa em x %.0f..%.0f y %.0f..%.0f\n", cx0, cx1, cy0, cy1);
  ok(cy0 >= 140.0f, "sign below the top of the image (before: y=120, in the black bar)");

  printf("\n%s (%d failure%s)\n", failures ? "FALHOU" : "ass_area: ok", failures, failures == 1 ? "" : "s");
  return failures ? 1 : 0;
}
