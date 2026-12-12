// "Appears flickering" and "late" (#92, C9 on 23/09/2026). The real src/ass_render.c
// of the project, with Homebrew's libass and a fake GL (tests/ass_pisca_gl.h),
// drawn at 60 Hz like the player:
//  [1] clock in steps of ~200 ms (the C9's raw currentTime: 197..247 ms,
//      77 % above 200): no empty frame in the middle of a line. Before, a
//      jump > 200 ms erased the frame — it flickered on every event.
//  [2] a new mkvass batch (subtitle_update_body -> ass_render_update)
//      in the middle of a line does not erase the screen. Before, each batch reloaded everything.
//  [3] the line enters at most ~2 frames after Start with a fine clock.
//  [4] the texture is only resent when the frame changes, not every frame.
//  [5] seek (jump > 1.5 s) still clears.
#include "../src/ass_render.h"
#include "../src/gfx.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static long uploads, generated;
static int redWatched;
void test_glGenTextures(GLsizei n, GLuint *t) { static GLuint next = 1; int i; for (i = 0; i < n; i++) t[i] = next++; generated += n; }
void test_glDeleteTextures(GLsizei n, const GLuint *t) { (void)n; (void)t; }
void test_glBindTexture(GLenum a, GLuint t) { (void)a; (void)t; }
void test_glTexImage2D(GLenum a, GLint b, GLint c, GLsizei w, GLsizei h, GLint d, GLenum e, GLenum f, const void *p) {
  (void)a; (void)b; (void)c; (void)d; (void)e; (void)f; uploads++;
  if (p && w > 0 && h > 0) {
    const unsigned char *px = p;
    unsigned long sr = 0, sg = 0, sb = 0;
    for (int i = 0; i < w * h; i++) if (px[i*4+3] > 32) {
      sr += px[i*4]; sg += px[i*4+1]; sb += px[i*4+2];
    }
    if (sr > 1000 && sr > sg * 2 && sr > sb * 2) redWatched = 1;
  }
}
void test_glTexParameteri(GLenum a, GLenum b, GLint c) { (void)a; (void)b; (void)c; }
float gfx_tex_aspect_current;
void gfx_tex_forget(GLuint tex) { (void)tex; }
void gfx_rect(GfxRect r, GLuint tex, GfxMode mode, float focus, float radius, float border,
              float borderA, float cr, float cg, float cb, float a) {
  (void)r; (void)tex; (void)mode; (void)focus; (void)radius; (void)border; (void)borderA;
  (void)cr; (void)cg; (void)cb; (void)a; }

static int failures;
static void ok(int c, const char *o) { printf("%s %s\n", c ? "ok   " : "FALHA", o); if (!c) failures++; }

#define CAB "[Script Info]\nScriptType: v4.00+\nPlayResX: 640\nPlayResY: 360\n\n" \
  "[V4+ Styles]\nFormat: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding\n" \
  "Style: Default,Inter Display,28,&H00FFFFFF,&H000000FF,&H00000000,&H64000000,0,0,0,0,100,100,0,0,1,2,0,2,20,20,20,1\n\n" \
  "[Events]\nFormat: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\n"
// Two back-to-back lines (as fansubs do): 1.000-3.000 and 3.000-6.000.
static const char *DOC1 = CAB
  "Dialogue: 0,0:00:01.00,0:00:03.00,Default,,0,0,0,,Primeira fala\n"
  "Dialogue: 0,0:00:03.00,0:00:06.00,Default,,0,0,0,,Segunda fala colada\n";
// The next batch: the same ones and one more far ahead.
static const char *DOC2 = CAB
  "Dialogue: 0,0:00:01.00,0:00:03.00,Default,,0,0,0,,Primeira fala\n"
  "Dialogue: 0,0:00:03.00,0:00:06.00,Default,,0,0,0,,Segunda fala colada\n"
  "Dialogue: 0,0:00:20.00,0:00:22.00,Default,,0,0,0,,Terceira, do lote novo\n";

static char *read_in(const char *c, size_t *n) {
  FILE *f = fopen(c, "rb"); char *b; long t;
  if (!f) return NULL;
  fseek(f, 0, SEEK_END); t = ftell(f); fseek(f, 0, SEEK_SET);
  b = malloc((size_t)t); if (b && fread(b, 1, (size_t)t, f) != (size_t)t) { free(b); b = NULL; }
  fclose(f); *n = (size_t)t; return b;
}

static void frame_(void) { usleep(16667); }

int main(void) {
  size_t tf; char *source2 = read_in("deploy/app/fonts/InterDisplay-Regular.ttf", &tf);
  double t; int empty = 0, withText = 0, first = -1, k, n;
  unsigned g = 7;
  long frames = 0;
  if (!source2) { printf("font missing\n"); return 2; }
  ass_render_gen(g); ass_render_clear_sources();
  ass_render_add_source("InterDisplay-Regular.ttf", source2, tf);
  ok(ass_render_load(DOC1, strlen(DOC1), g) == 1, "documento carregado");

  printf("[1] relogio aos degraus de 200-247 ms, 60 Hz, de 0,8 s a 5,8 s\n");
  printf("[2] lote novo (assrender_atualizar) em 2,0 s, no meio da primeira fala\n");
  { double step = 0.8, next = 0.8; int updated = 0; srand(92);
    for (t = 0.8; t < 5.8; t += 1.0 / 60.0) {
      if (t >= next) { step = next; next += 0.197 + (rand() % 51) / 1000.0; }
      if (!updated && t >= 2.0) {
        ok(ass_render_update(DOC2, strlen(DOC2), g) == 1, "new batch accepted in the same generation");
        updated = 1;
      }
      n = ass_render_draw(step, 0, 1.0f, 0, 0, 1920, 1080);
      frames++;
      if (step >= 1.25 && step < 5.75) { if (n > 0) withText++; else empty++; }
      frame_();
    } }
  printf("    %d frames with a line, %d empty in the middle of the lines\n", withText, empty);
  ok(empty == 0, "no empty frame between 1.25 s and 5.75 s (before: flickers at every step)");

  printf("[3] relogio fino: a fala entra perto do Start\n");
  ass_render_gen(++g); ass_render_load(DOC2, strlen(DOC2), g);
  for (k = 0, t = 19.5; t < 20.5; t += 1.0 / 60.0, k++) {
    n = ass_render_draw(t, 0, 1.0f, 0, 0, 1920, 1080);
    if (n > 0 && first < 0) first = k;
    frame_();
  }
  { double entered = 19.5 + first / 60.0;
    printf("    Start 20,000 s; primeira imagem no quadro de %.3f s (%+.0f ms)\n", entered, (entered - 20.0) * 1000);
    ok(first >= 0 && entered - 20.0 <= 0.050, "came in within 50 ms (3 frames) after Start"); }

  printf("[4] textura so muda quando o quadro muda\n");
  { long u0 = uploads, q = 0;
    for (t = 20.6; t < 21.6; t += 1.0 / 60.0) { ass_render_draw(t, 0, 1.0f, 0, 0, 1920, 1080); frame_(); q++; }
    printf("    %ld frames stopped on the same line: %ld texture uploads\n", q, uploads - u0);
    ok(uploads - u0 <= 4, "still line: at most 4 uploads in 1 s (before: 1 per image per frame)"); }

  printf("[5] seek de 21,6 s para 2,0 s limpa o quadro velho\n");
  n = ass_render_draw(2.0, 0, 1.0f, 0, 0, 1920, 1080);
  ok(n == 0, "on the seek frame, nothing of the 21 s line");
  for (k = 0; k < 30 && n <= 0; k++) { frame_(); n = ass_render_draw(2.0 + k / 60.0, 0, 1.0f, 0, 0, 1920, 1080); }
  ok(n > 0, "the 2.0 s line shows right after the seek");

  printf("[6] mudar a cor da fala ASS atualiza o bitmap sem recarregar a faixa\n");
  ass_render_set_style(0, 1, 0xff3030, 0, 5);
  for (k = 0; k < 30 && !redWatched; k++) {
    ass_render_draw(2.2 + k / 60.0, 0, 1.0f, 0, 0, 1920, 1080);
    frame_();
  }
  ok(redWatched, "cor escolhida no app aparece nos glifos ASS");
  (void)frames;
  printf("\n%s (%d failure%s)\n", failures ? "FALHOU" : "ass_pisca: ok", failures, failures == 1 ? "" : "s");
  return failures ? 1 : 0;
}
