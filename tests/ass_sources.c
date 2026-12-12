// C9 crash on 22/09/2026 (#92): the app aborted at
//   ass_render.c:3069: ass_start_frame: Assertion
//   `render_priv->library->num_fontdata > render_priv->num_emfonts' failed.
// right after the SECOND subtitle delivery from mkvass. Each delivery did
// ass_render_clear_sources (ass_clear_fonts) and attached the fonts again; libass's
// count shrank and the next frame aborted.
//
// Here the real src/ass_render.c, with Homebrew's libass, repeats what
// mkvass does on every batch and on every track/episode switch, and renders one
// frame after each step. With the old code this binary ABORTS at
// step [2] (checked before the fix).
#include "../src/ass_render.h"
#include "../src/gfx.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// ass_render.c draws via gfx_rect; here there is no GL, and none of that is called.
float gfx_tex_aspect_current;
void gfx_tex_forget(GLuint tex) { (void)tex; }
void gfx_rect(GfxRect r, GLuint tex, GfxMode mode, float focus,
              float parx, float pary, float radius,
              float cr, float cg, float cb, float ca) {
  (void)r; (void)tex; (void)mode; (void)focus; (void)parx; (void)pary; (void)radius;
  (void)cr; (void)cg; (void)cb; (void)ca;
}

static int failures;
static void ok(int c, const char *o) { printf("  %-60s %s\n", o, c ? "ok" : "FALHOU"); if (!c) failures++; }

static char *read_in(const char *c, size_t *n) {
  FILE *f = fopen(c, "rb"); long t; char *b;
  if (!f) return NULL;
  fseek(f, 0, SEEK_END); t = ftell(f); fseek(f, 0, SEEK_SET);
  b = malloc((size_t)t);
  if (fread(b, 1, (size_t)t, f) != (size_t)t) { fclose(f); free(b); return NULL; }
  fclose(f); *n = (size_t)t; return b;
}

static const char *DOC =
  "[Script Info]\nScriptType: v4.00+\nPlayResX: 640\nPlayResY: 360\n\n"
  "[V4+ Styles]\nFormat: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding\n"
  "Style: Default,Inter Display,28,&H00FFFFFF,&H000000FF,&H00000000,&H64000000,0,0,0,0,100,100,0,0,1,2,0,2,20,20,20,1\n\n"
  "[Events]\nFormat: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\n"
  "Dialogue: 0,0:00:00.00,0:00:09.00,Default,,0,0,0,,Fala que precisa aparecer\n";

static const char *NAMES[3] = { "InterDisplay-Regular.ttf", "InterDisplay-Bold.ttf", "InterDisplay-Medium.ttf" };
static char *source2[3]; static size_t sizeSource[3];
static unsigned g;

// What mkvass.c:entregarCorpoSeAtual does on every batch: clears, attaches, loads.
static int delivery(int nSources2) {
  int i;
  ass_render_gen(++g);
  ass_render_clear_sources();
  for (i = 0; i < nSources2; i++) ass_render_add_source(NAMES[i % 3], source2[i % 3], sizeSource[i % 3]);
  ass_render_clear();
  if (!ass_render_load(DOC, strlen(DOC), g)) return -2;
  return ass_render_frame_cpu(1.0);
}

int main(void) {
  int i, n;
  for (i = 0; i < 3; i++) {
    char c[256]; snprintf(c, sizeof c, "deploy/app/fonts/%s", NAMES[i]);
    source2[i] = read_in(c, &sizeSource[i]);
    if (!source2[i]) { printf("font missing: %s\n", c); return 2; }
  }
  printf("[1] primeira entrega com 3 fontes anexadas\n");
  n = delivery(3); ok(n > 0, "frame with images");
  printf("[2] segunda entrega, mesmas 3 fontes (o lote seguinte do mkvass)\n");
  n = delivery(3); ok(n > 0, "frame with images (before: aborted here)");
  printf("[3] troca para faixa/episodio com MENOS fontes\n");
  n = delivery(1); ok(n > 0, "1 font: frame without aborting");
  n = delivery(0); ok(n > 0, "0 fonts (external subtitle): frame without aborting");
  printf("[4] mil lotes seguidos nao fazem a biblioteca crescer sem fim\n");
  for (i = 0; i < 1000 && n > 0; i++) n = delivery(3);
  ok(n > 0, "1000 deliveries, last frame with images");
  printf("[5] teto: 200 fontes DIFERENTES reiniciam a biblioteca sem abortar\n");
  { char *trash = malloc(4096);
    ass_render_gen(++g); ass_render_clear_sources();
    for (i = 0; i < 200; i++) {
      char name_str[32]; memset(trash, i, 4096); snprintf(name_str, sizeof name_str, "falsa-%d.ttf", i);
      ass_render_add_source(name_str, trash, 4096);
      if (i % 50 == 49) { ass_render_clear(); ass_render_load(DOC, strlen(DOC), g);
                          ass_render_frame_cpu(1.0); }
    }
    free(trash); }
  n = delivery(3); ok(n > 0, "after the restart, frame with images");
  printf("\n%s (%d failure%s)\n", failures ? "FALHOU" : "tudo ok", failures, failures == 1 ? "" : "s");
  return failures ? 1 : 0;
}
