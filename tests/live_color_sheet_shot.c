// LIVE COLOR CONTACT SHEET (tests/live_color_sheet_shot.sh): each title with the background, the logo and the colors
// live_color_extract pulled from each. Usage:
//   cv-folha saida.png titulo1 fundo1.jpg logo1.png [titulo2 fundo2 logo2 ...]
// logo can be "-".
#include <SDL2/SDL.h>
#include <SDL2/SDL_image.h>
#include <SDL2/SDL_ttf.h>
#include <stdio.h>
#include <string.h>
#include "live_color.h"
char *data_read(const char *n) { (void)n; return 0; }
int data_write_light(const char *a, const char *b) { (void)a; (void)b; return 1; }

static TTF_Font *source2, *sourceB;
static Uint32 color(SDL_Surface *s, const float c[3]) {
  return SDL_MapRGB(s->format, (Uint8)(c[0] * 255 + .5f), (Uint8)(c[1] * 255 + .5f), (Uint8)(c[2] * 255 + .5f));
}
static void box(SDL_Surface *s, int x, int y, int w, int h, const float c[3]) {
  SDL_Rect r = { x, y, w, h }; SDL_FillRect(s, &r, color(s, c));
}
static void text(SDL_Surface *s, TTF_Font *f, const char *t, int x, int y, Uint8 v) {
  SDL_Color c = { v, v, v, 255 };
  SDL_Surface *g = TTF_RenderUTF8_Blended(f, t, c);
  SDL_Rect r = { x, y, 0, 0 };
  if (!g) return;
  SDL_BlitSurface(g, NULL, s, &r); SDL_FreeSurface(g);
}
static void degrade(SDL_Surface *s, int x, int y, int w, int h, const float g[3][3], int pill) {
  int i, j;
  for (j = 0; j < h; j++) for (i = 0; i < w; i++) {
    float tt = ((float)i / w) * 0.8f + ((float)j / h) * 0.2f, c[3];
    int k;
    if (pill) {
      float r = h * 0.5f, cx = i < r ? r : (i > w - r ? w - r : i), dx = i - cx, dy = j - r;
      if (dx * dx + dy * dy > r * r) continue;
    }
    for (k = 0; k < 3; k++)
      c[k] = tt < 0.5f ? g[0][k] + (g[1][k] - g[0][k]) * (tt / 0.5f)
                       : g[1][k] + (g[2][k] - g[1][k]) * ((tt - 0.5f) / 0.5f);
    ((Uint32 *)((Uint8 *)s->pixels + (y + j) * s->pitch))[x + i] = color(s, c);
  }
}
static void fit(SDL_Surface *dst, SDL_Surface *src, int x, int y, int w, int h) {
  float a = (float)src->w / src->h;
  int ww = w, hh = (int)(w / a);
  if (hh > h) { hh = h; ww = (int)(h * a); }
  { SDL_Rect r = { x + (w - ww) / 2, y + (h - hh) / 2, ww, hh }; SDL_BlitScaled(src, NULL, dst, &r); }
}
static void hex(char *d, const float c[3]) {
  sprintf(d, "#%02x%02x%02x", (int)(c[0] * 255 + .5f), (int)(c[1] * 255 + .5f), (int)(c[2] * 255 + .5f));
}

int main(int argc, char **argv) {
  int n = (argc - 2) / 3, i, H = 150;
  SDL_Surface *sheet;
  static const float dark[3] = { 0.051f, 0.051f, 0.051f }, gray[3] = { 0.16f, 0.16f, 0.17f };
  SDL_Init(0); IMG_Init(IMG_INIT_PNG | IMG_INIT_JPG); TTF_Init();
  source2 = TTF_OpenFont("deploy/app/fonts/InterDisplay-Regular.ttf", 15);
  sourceB = TTF_OpenFont("deploy/app/fonts/InterDisplay-Bold.ttf", 20);
  sheet = SDL_CreateRGBSurfaceWithFormat(0, 1500, 40 + n * H, 32, SDL_PIXELFORMAT_ARGB8888);
  SDL_FillRect(sheet, NULL, color(sheet, dark));
  text(sheet, source2, "fundo | logo | ARTE: destaque, degrade, luzes E/D/T/B | LOGO: destaque, degrade | FINAL (cor da logo ligada)", 10, 10, 200);
  printf("%-24s %-9s %-9s %-26s %-9s %-26s\n", "titulo", "arte", "base", "degrade arte", "logo", "degrade logo");
  for (i = 0; i < n; i++) {
    const char *name_str = argv[2 + i * 3], *fb = argv[3 + i * 3], *fl = argv[4 + i * 3];
    int y = 40 + i * H;
    LiveColorPalette pa, pl;
    SDL_Surface *b = IMG_Load(fb), *l = strcmp(fl, "-") ? IMG_Load(fl) : NULL;
    const LiveColorPalette *end_pos;
    char h1[16], h2[16], h3[16], g1[3][16], g2[3][16];
    memset(&pl, 0, sizeof pl);
    if (!b) { fprintf(stderr, "sem %s\n", fb); continue; }
    { SDL_Surface *t = SDL_ConvertSurfaceFormat(b, SDL_PIXELFORMAT_ABGR8888, 0);
      live_color_extract(t->pixels, t->w, t->h, t->pitch, &pa); SDL_FreeSurface(t); }
    if (l) { SDL_Surface *t = SDL_ConvertSurfaceFormat(l, SDL_PIXELFORMAT_ABGR8888, 0);
      live_color_extract(t->pixels, t->w, t->h, t->pitch, &pl); SDL_FreeSurface(t); }
    fit(sheet, b, 10, y + 5, 240, 135);
    box(sheet, 260, y + 5, 230, 135, gray);
    if (l) fit(sheet, l, 265, y + 10, 220, 125);
    // ARTE
    box(sheet, 505, y + 10, 60, 60, pa.ok ? pa.accent : dark);
    degrade(sheet, 575, y + 10, 150, 60, (const float (*)[3])pa.grad, 0);
    { int k; for (k = 0; k < 4; k++) box(sheet, 505 + k * 56, y + 80, 50, 26, pa.region[k]); }
    box(sheet, 505, y + 112, 220, 22, pa.base);
    // LOGO
    if (l) {
      box(sheet, 745, y + 10, 60, 60, pl.ok ? pl.accent : dark);
      degrade(sheet, 815, y + 10, 150, 60, (const float (*)[3])pl.grad, 0);
      text(sheet, source2, pl.ok ? (pl.transparent ? "logo (transp.)" : "logo") : "logo sem cor", 745, y + 80, 170);
    }
    // FINAL
    end_pos = (l && pl.ok) ? &pl : &pa;
    box(sheet, 985, y + 5, 500, 135, pa.base);
    if (end_pos->ok) {
      degrade(sheet, 1005, y + 25, 200, 64, (const float (*)[3])end_pos->grad, 1);
      { SDL_Rect r = { 1215, y + 25, 200, 64 };
        SDL_FillRect(sheet, &r, color(sheet, end_pos->accent)); }
      text(sheet, sourceB, "Reproduzir", 1050, y + 43, 255);
      text(sheet, sourceB, "Reproduzir", 1262, y + 43, 255);
    } else text(sheet, sourceB, "(padrao: branco)", 1010, y + 43, 220);
    text(sheet, source2, name_str, 1005, y + 104, 230);
    hex(h1, pa.accent); hex(h2, pa.base); hex(h3, pl.accent);
    { int k; for (k = 0; k < 3; k++) { hex(g1[k], pa.grad[k]); hex(g2[k], pl.grad[k]); } }
    printf("%-24s %-9s %-9s %s %s %s %-9s %s %s %s%s\n", name_str, pa.ok ? h1 : "(none)", h2,
           g1[0], g1[1], g1[2], (l && pl.ok) ? h3 : "(none)", g2[0], g2[1], g2[2],
           l ? "" : "");
    SDL_FreeSurface(b); if (l) SDL_FreeSurface(l);
  }
  IMG_SavePNG(sheet, argv[1]);
  printf("folha: %s\n", argv[1]);
  return 0;
}
