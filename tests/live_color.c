// Live color (src/live_color.c): extraction on synthetic images, contrast rule,
// debounce, priority, interpolation and corviva.txt. Only the module and this
// file — data.c is swapped for the two in-memory stubs below.
#include "../src/live_color.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static int failures;
static void ok(int c, const char *o) { printf("%s %s\n", c ? "ok   " : "FALHA", o); if (!c) failures++; }

// --- data.c em memoria
static char *file;
char *data_read(const char *name_str) {
  (void)name_str;
  if (!file) return NULL;
  { char *c = malloc(strlen(file) + 1); strcpy(c, file); return c; }
}
int data_write_light(const char *name_str, const char *content) {
  (void)name_str;
  free(file);
  file = malloc(strlen(content) + 1);
  strcpy(file, content);
  return 1;
}

// --- imagens
static unsigned char img[1280 * 720 * 4];
static unsigned rnd = 12345;
static int rnd_(int n) { rnd = rnd * 1103515245u + 12345u; return (int)((rnd >> 16) % (unsigned)n); }
static void paint(int w, int h, int x0, int y0, int x1, int y1, int r, int g, int b, int a, int noise) {
  int x, y;
  for (y = y0; y < y1; y++) for (x = x0; x < x1; x++) {
    unsigned char *q = img + ((size_t)y * w + x) * 4;
    int d = noise ? rnd_(2 * noise + 1) - noise : 0;
    int v[3] = { r + d, g + d, b + d }, k;
    for (k = 0; k < 3; k++) q[k] = (unsigned char)(v[k] < 0 ? 0 : v[k] > 255 ? 255 : v[k]);
    q[3] = (unsigned char)a;
  }
  (void)h;
}
static float hue(const float rgb[3]) {
  float lab[3];
  live_color_srgb_to_oklab(rgb, lab);
  return atan2f(lab[2], lab[1]) * 57.29578f;
}
static float difHue(float a, float b) {
  float d = fabsf(a - b);
  while (d > 360.0f) d -= 360.0f;
  return d > 180.0f ? 360.0f - d : d;
}

static const float WHITE[3] = { 1, 1, 1 }, BG[3] = { 0.051f, 0.051f, 0.051f };

static void ruleOfContrast(const LiveColorPalette *p, const char *name_str) {
  char m[160];
  float cb = live_color_contrast(p->accent, WHITE), cf = live_color_contrast(p->accent, BG);
  float lumGamma = 0.2126f * p->accent[0] + 0.7152f * p->accent[1] + 0.0722f * p->accent[2];
  // 3.2:1 is the WCAG LARGE TEXT floor (3:1) with margin: the text on the
  // highlight is a button label and a focused-row label, 26-30 px at 1080p. See
  // CV_TEXT_MIN in live_color.c for why it left 4.5.
  snprintf(m, sizeof m, "%s: texto branco sobre o destaque %.2f:1 (>= 3,2)", name_str, cb);
  ok(cb >= 3.2f, m);
  { int k; for (k = 0; k < 3; k++) {
      float cg = live_color_contrast(p->grad[k], WHITE);
      snprintf(m, sizeof m, "%s: white text at stop %d of the gradient %.2f:1", name_str, k, cg);
      ok(cg >= 3.0f, m); } }
  snprintf(m, sizeof m, "%s: destaque sobre #0D0D0D %.2f:1 (>= 3, anel de foco)", name_str, cf);
  ok(cf >= 3.0f, m);
  // settings_accent_ink: dark ink only above 0.88 — the highlight must fall in
  // the WHITE ink branch, otherwise the 4.5:1 above is not what appears.
  snprintf(m, sizeof m, "%s: falls into the white ink branch (lum %.2f <= 0.88)", name_str, lumGamma);
  ok(lumGamma <= 0.88f, m);
  { float c = live_color_contrast(p->base, BG);
    snprintf(m, sizeof m, "%s: base tingida perto do #0D0D0D (%.2f:1 <= 1,25)", name_str, c);
    ok(c <= 1.25f, m); }
}

static void frames(int n, float dt, int mode, int red, const char *key2, int prio) {
  int i;
  for (i = 0; i < n; i++) {
    if (key2) live_color_set(key2, prio);
    live_color_frame(dt, mode, 1, red);
  }
}
static int same3(const float a[3], const float b[3], float tol) {
  return fabsf(a[0] - b[0]) <= tol && fabsf(a[1] - b[1]) <= tol && fabsf(a[2] - b[2]) <= tol;
}

int main(void) {
  LiveColorPalette blue, orange, p;
  const int W = 320, H = 180;
  char m[200];

  // [1] almost all blue, with dark shadows and a gray strip: comes out blue.
  paint(W, H, 0, 0, W, H, 30, 80, 180, 255, 12);
  paint(W, H, 0, 0, W, 30, 10, 10, 14, 255, 4);
  paint(W, H, 0, 150, W, H, 128, 128, 128, 255, 6);
  ok(live_color_extract(img, W, H, W * 4, &blue) == 1, "azul: tem cor");
  snprintf(m, sizeof m, "azul: destaque azulado (%.2f %.2f %.2f)", blue.accent[0], blue.accent[1], blue.accent[2]);
  ok(blue.accent[2] > blue.accent[0] && blue.accent[2] > blue.accent[1], m);
  { float source2[3] = { 30 / 255.0f, 80 / 255.0f, 180 / 255.0f };
    snprintf(m, sizeof m, "blue: hue %.1f degrees from the art's (<= 12)", difHue(hue(blue.accent), hue(source2)));
    ok(difHue(hue(blue.accent), hue(source2)) <= 12.0f, m); }
  ok(blue.base[2] >= blue.base[0], "blue: the base leans blue");
  ruleOfContrast(&blue, "azul");

  // [2] shades of gray: no color, falls to the default.
  { int x; for (x = 0; x < W; x++) paint(W, H, x, 0, x + 1, H, x * 255 / W, x * 255 / W, x * 255 / W, 255, 3); }
  ok(live_color_extract(img, W, H, W * 4, &p) == 0 && !p.ok, "gray: no color (uses the default)");
  ok(same3(p.accent, WHITE, 0.001f), "cinza: devolve o branco padrao");

  // [3] B&W with a red logo of 1% of the area: still no color.
  paint(W, H, 0, 0, W, H, 20, 20, 20, 255, 5);
  paint(W, H, 0, 90, W, H, 230, 230, 230, 255, 5);
  paint(W, H, 10, 10, 42, 28, 220, 30, 30, 255, 0);
  ok(live_color_extract(img, W, H, W * 4, &p) == 0, "B&W with a small logo: no color");

  // [4] transparent (cropped logo): no color.
  paint(W, H, 0, 0, W, H, 30, 80, 180, 0, 0);
  ok(live_color_extract(img, W, H, W * 4, &p) == 0, "transparent: no color");

  // [5] orange poster with desaturated blue sky: the highlight is the saturated one.
  paint(W, H, 0, 0, W, H, 90, 110, 130, 255, 8);        // ceu cinza-azulado (60%)
  paint(W, H, 0, 110, W, H, 235, 120, 20, 255, 10);     // laranja (40%)
  ok(live_color_extract(img, W, H, W * 4, &orange) == 1, "laranja: tem cor");
  { float source2[3] = { 235 / 255.0f, 120 / 255.0f, 20 / 255.0f };
    snprintf(m, sizeof m, "laranja: o destaque e o laranja saturado (%.1f graus)", difHue(hue(orange.accent), hue(source2)));
    ok(difHue(hue(orange.accent), hue(source2)) <= 15.0f, m); }
  ruleOfContrast(&orange, "laranja");

  // [6] each hue, light and dark: the contrast rule holds for all.
  { static const int colors[][3] = {
      { 255, 40, 40 }, { 255, 150, 0 }, { 255, 230, 40 }, { 60, 220, 60 },
      { 40, 230, 230 }, { 60, 90, 255 }, { 160, 60, 230 }, { 255, 80, 180 },
      { 90, 20, 20 }, { 20, 60, 30 }, { 255, 200, 200 }, { 200, 255, 220 } };
    int i;
    for (i = 0; i < (int)(sizeof colors / sizeof *colors); i++) {
      char name_str[40];
      paint(W, H, 0, 0, W, H, colors[i][0], colors[i][1], colors[i][2], 255, 6);
      snprintf(name_str, sizeof name_str, "#%02x%02x%02x", colors[i][0], colors[i][1], colors[i][2]);
      if (!live_color_extract(img, W, H, W * 4, &p)) {
        snprintf(m, sizeof m, "%s: tem cor", name_str); ok(0, m); continue;
      }
      ruleOfContrast(&p, name_str);
    }
  }

  // [7] cost: 1280x720, the LG's highlight texture in Performance mode.
  { int i, n = 2000; clock_t c0;
    double us;
    paint(1280, 720, 0, 0, 1280, 720, 30, 80, 180, 255, 20);
    c0 = clock();
    for (i = 0; i < n; i++) live_color_extract(img, 1280, 720, 1280 * 4, &p);
    us = (double)(clock() - c0) * 1e6 / CLOCKS_PER_SEC / n;
    snprintf(m, sizeof m, "extracao 1280x720: %.1f us por arte no Mac (teto 500)", us);
    ok(us < 500.0, m); }

  // [8] movimento: debounce, prioridade, chegada, OKLab.
  live_color_reset();
  live_color_annotate("https://arte/azul", &blue);
  live_color_annotate("https://arte/laranja", &orange);
  frames(1, 1 / 60.0f, LIVE_COLOR_SIMPLE, 0, NULL, 0);          // arranque: branco
  { float a[3]; live_color_accent(&a[0], &a[1], &a[2]);
    ok(same3(a, WHITE, 0.001f), "no title: default highlight (white)"); }
  // alternating every 100 ms (fast scrolling): no swap
  { int i;
    for (i = 0; i < 10; i++) frames(6, 1 / 60.0f, LIVE_COLOR_SIMPLE, 0,
                                     (i & 1) ? "https://arte/azul" : "https://arte/laranja", LIVE_COLOR_HOME);
    ok(live_color_retargets() == 0, "fast scrolling (100 ms per title): no color change"); }
  // settled on blue: swaps, and in 150 + 450 ms it arrives
  frames(9, 1 / 60.0f, LIVE_COLOR_SIMPLE, 0, "https://arte/azul", LIVE_COLOR_HOME);   // 150 ms
  ok(live_color_retargets() == 1, "150 ms still: one change");
  { float a[3], lab0[3], labA[3], d0, d1;
    live_color_srgb_to_oklab(WHITE, lab0);
    live_color_srgb_to_oklab(blue.accent, labA);
    frames(13, 1 / 60.0f, LIVE_COLOR_SIMPLE, 0, "https://arte/azul", LIVE_COLOR_HOME);  // ~225 ms
    live_color_accent(&a[0], &a[1], &a[2]);
    { float l[3]; live_color_srgb_to_oklab(a, l);
      d0 = sqrtf((l[0]-lab0[0])*(l[0]-lab0[0]) + (l[1]-lab0[1])*(l[1]-lab0[1]) + (l[2]-lab0[2])*(l[2]-lab0[2]));
      d1 = sqrtf((l[0]-labA[0])*(l[0]-labA[0]) + (l[1]-labA[1])*(l[1]-labA[1]) + (l[2]-labA[2])*(l[2]-labA[2])); }
    // Smooth exit: at half the time it has already covered well over half.
    snprintf(m, sizeof m, "half the time: closer to the target (%.3f) than the origin (%.3f)", d1, d0);
    ok(d1 < d0 && d0 > 0.02f, m);
    frames(20, 1 / 60.0f, LIVE_COLOR_SIMPLE, 0, "https://arte/azul", LIVE_COLOR_HOME);
    live_color_accent(&a[0], &a[1], &a[2]);
    ok(same3(a, blue.accent, 0.002f), "450 ms later: exactly the blue highlight"); }
  // priority: in the same frame the home asks for orange and the detail asks for blue
  { int r0 = live_color_retargets(), i; float a[3];
    for (i = 0; i < 60; i++) {
      live_color_set("https://arte/laranja", LIVE_COLOR_HOME);
      live_color_set("https://arte/azul", LIVE_COLOR_DETAIL);
      live_color_frame(1 / 60.0f, LIVE_COLOR_SIMPLE, 1, 0);
    }
    live_color_accent(&a[0], &a[1], &a[2]);
    ok(live_color_retargets() == r0 && same3(a, blue.accent, 0.002f), "detail beats home in the same frame"); }
  // ninguem pede (Ajustes, guia): fica a ultima
  { float a[3]; frames(120, 1 / 60.0f, LIVE_COLOR_SIMPLE, 0, NULL, 0);
    live_color_accent(&a[0], &a[1], &a[2]);
    ok(same3(a, blue.accent, 0.002f), "screen without a title: keeps the last one's color"); }
  // stylized: the background becomes the base; simple: back to #0D0D0D
  frames(40, 1 / 60.0f, LIVE_COLOR_STYLED, 0, NULL, 0);
  ok(same3(nv_color_bg_live, blue.base, 0.002f), "stylized: background = base tinted from the art");
  frames(40, 1 / 60.0f, LIVE_COLOR_SIMPLE, 0, NULL, 0);
  ok(same3(nv_color_bg_live, BG, 0.002f), "simples: fundo volta a #0D0D0D");
  // reduced animations: swaps on the first frame after settling
  { float a[3];
    frames(10, 1 / 60.0f, LIVE_COLOR_SIMPLE, 1, "https://arte/laranja", LIVE_COLOR_PLAYER);
    live_color_accent(&a[0], &a[1], &a[2]);
    ok(same3(a, orange.accent, 0.002f), "reduced animations: no transition"); }
  // desligado: branco
  { float a[3]; frames(40, 1 / 60.0f, LIVE_COLOR_OFF, 0, NULL, 0);
    live_color_accent(&a[0], &a[1], &a[2]);
    ok(same3(a, WHITE, 0.002f), "desligado: branco"); }
  // art still without a palette: waits, no swap
  { int r0 = live_color_retargets();
    frames(60, 1 / 60.0f, LIVE_COLOR_SIMPLE, 0, "https://arte/nao-decodificada", LIVE_COLOR_HOME);
    ok(live_color_retargets() == r0 + 1, "art without a palette yet: keeps the previous one (only coming back from off counts)");
    { float a[3]; live_color_accent(&a[0], &a[1], &a[2]);
      ok(same3(a, orange.accent, 0.002f), "...e a anterior e a do laranja"); }
    live_color_annotate("https://arte/nao-decodificada", &blue);   // o decode chegou
    frames(40, 1 / 60.0f, LIVE_COLOR_SIMPLE, 0, "https://arte/nao-decodificada", LIVE_COLOR_HOME);
    { float a[3]; live_color_accent(&a[0], &a[1], &a[2]);
      ok(same3(a, blue.accent, 0.002f), "o decode chegou: troca sozinha"); } }


  // [10] SKIN DOESN'T BEAT THE SHIRT (the owner's photo, 25/09: "Prenda-me Se For
  // Capaz", white background, blue shirt, face and arms): more skin than blue
  // in the area, and the highlight must come out BLUE.
  { LiveColorPalette pc;
    paint(W, H, 0, 0, W, H, 236, 236, 240, 255, 4);        // fundo branco
    paint(W, H, 100, 0, 230, 110, 226, 150, 112, 255, 10); // rosto/bracos (40%)
    paint(W, H, 90, 110, 240, H, 90, 150, 215, 255, 10);   // camisa azul (19%)
    paint(W, H, 60, 150, 260, 175, 220, 140, 100, 255, 8); // bracos cruzados
    ok(live_color_extract(img, W, H, W * 4, &pc) == 1, "pele x camisa: tem cor");
    { float blueF[3] = { 90 / 255.0f, 150 / 255.0f, 215 / 255.0f };
      snprintf(m, sizeof m, "skin x shirt: blue highlight (%.0f degrees from the shirt)", difHue(hue(pc.accent), hue(blueF)));
      ok(difHue(hue(pc.accent), hue(blueF)) <= 20.0f, m); }
    // And skin alone still gives color (dominant from afar): a portrait with
    // nothing else doesn't fall to white.
    paint(W, H, 0, 0, W, H, 20, 18, 16, 255, 3);
    paint(W, H, 60, 20, 260, 170, 226, 150, 112, 255, 10);
    ok(live_color_extract(img, W, H, W * 4, &pc) == 1, "skin only: still has color"); }

  // [11] light-blue + navy LOGO with transparency: it's a logo, and the
  // gradient has BOTH colors (the lighter one first).
  { LiveColorPalette pl;
    paint(W, H, 0, 0, W, H, 0, 0, 0, 0, 0);                  // transparente
    paint(W, H, 40, 30, 280, 80, 40, 160, 240, 255, 0);      // azul-claro
    paint(W, H, 20, 90, 250, 140, 25, 60, 205, 255, 0);      // azul-marinho
    paint(W, H, 90, 45, 200, 60, 255, 255, 255, 255, 0);     // letras brancas
    ok(live_color_extract(img, W, H, W * 4, &pl) == 1 && pl.transparent, "logo: tem cor e e transparente");
    { float Lc, Le, lab[3];
      live_color_srgb_to_oklab(pl.grad[0], lab); Lc = lab[0];
      live_color_srgb_to_oklab(pl.grad[2], lab); Le = lab[0];
      snprintf(m, sizeof m, "logo: degrade do claro (L %.2f) ao escuro (L %.2f)", Lc, Le);
      ok(Lc - Le >= 0.10f, m);
      ok(hue(pl.grad[0]) < -60.0f && hue(pl.grad[2]) < -60.0f, "logo: both stops are blue"); }
    // WHITE logo: no color (falls to the art).
    paint(W, H, 0, 0, W, H, 0, 0, 0, 0, 0);
    paint(W, H, 40, 60, 280, 120, 250, 250, 250, 255, 0);
    ok(live_color_extract(img, W, H, W * 4, &pl) == 0 && pl.transparent, "white logo: no color"); }

  // [12] LOGO COLOR: with the setting on, the highlight comes from the logo; off,
  // from the art. The logo only counts alongside a same-priority request.
  { LiveColorPalette logoBlue;
    float a[3];
    paint(W, H, 0, 0, W, H, 0, 0, 0, 0, 0);
    paint(W, H, 40, 30, 280, 140, 25, 60, 205, 255, 0);
    live_color_extract(img, W, H, W * 4, &logoBlue);
    live_color_reset();
    live_color_annotate("arte/laranja", &orange);
    live_color_annotate("logo/azul", &logoBlue);
    { int i; for (i = 0; i < 60; i++) {
        live_color_set("arte/laranja", LIVE_COLOR_DETAIL);
        live_color_set_logo("logo/azul", LIVE_COLOR_DETAIL);
        live_color_frame(1 / 60.0f, LIVE_COLOR_SIMPLE, 1, 0); } }
    live_color_accent(&a[0], &a[1], &a[2]);
    ok(same3(a, logoBlue.accent, 0.002f), "logo color on: logo highlight");
    { int i; for (i = 0; i < 40; i++) {
        live_color_set("arte/laranja", LIVE_COLOR_DETAIL);
        live_color_set_logo("logo/azul", LIVE_COLOR_DETAIL);
        live_color_frame(1 / 60.0f, LIVE_COLOR_SIMPLE, 0, 0); } }
    live_color_accent(&a[0], &a[1], &a[2]);
    ok(same3(a, orange.accent, 0.002f), "logo color off: art highlight");
    // The HOME's logo doesn't count for the DETAIL's request in the same frame.
    { int i; for (i = 0; i < 40; i++) {
        live_color_set("arte/laranja", LIVE_COLOR_DETAIL);
        live_color_set_logo("logo/azul", LIVE_COLOR_HOME);
        live_color_frame(1 / 60.0f, LIVE_COLOR_SIMPLE, 1, 0); } }
    live_color_accent(&a[0], &a[1], &a[2]);
    ok(same3(a, orange.accent, 0.002f), "logo of another priority doesn't count");

    // [13] GRADIENT and IMMERSIVE: the gradient turns on, the light comes in; SIMPLE removes them.
    { int i; for (i = 0; i < 40; i++) {
        live_color_set("arte/laranja", LIVE_COLOR_DETAIL);
        live_color_set_logo("logo/azul", LIVE_COLOR_DETAIL);
        live_color_frame(1 / 60.0f, LIVE_COLOR_GRADIENT, 1, 0); } }
    ok(nv_grad_active && same3(nv_grad_live[0], logoBlue.grad[0], 0.002f), "gradiente: degrade ligado, paradas do logo");
    ok(nv_ambient_force < 0.001f, "gradient: no ambient light");
    { int i; for (i = 0; i < 40; i++) live_color_frame(1 / 60.0f, LIVE_COLOR_IMMERSIVE, 1, 0); }
    ok(nv_ambient_force > 0.999f && same3(nv_ambient_live[0], orange.region[0], 0.002f),
       "immersive: full light, with the ART's regions (not the logo's)");
    { int i; for (i = 0; i < 40; i++) live_color_frame(1 / 60.0f, LIVE_COLOR_SIMPLE, 1, 0); }
    ok(!nv_grad_active && nv_ambient_force < 0.001f, "simples: degrade e luz desligados");
  }

  // [9] corviva.txt: the next startup is already born with the last scene's color.
  live_color_reset();
  live_color_annotate("https://arte/azul", &blue);
  frames(40, 1 / 60.0f, LIVE_COLOR_SIMPLE, 0, "https://arte/azul", LIVE_COLOR_HOME);
  live_color_write_if_need(1);
  ok(file && strstr(file, "cena ") != NULL, "corviva.txt gravado");
  live_color_reset();
  live_color_load();
  frames(1, 1 / 60.0f, LIVE_COLOR_STYLED, 0, NULL, 0);
  { float a[3]; live_color_accent(&a[0], &a[1], &a[2]);
    ok(same3(a, blue.accent, 1.0f / 255.0f + 0.001f), "startup: first frame already with the last scene's color");
    ok(same3(nv_color_bg_live, blue.base, 1.0f / 255.0f + 0.001f), "startup: and with its base");
    { LiveColorPalette read_f; (void)read_f; }
    frames(1, 1 / 60.0f, LIVE_COLOR_GRADIENT, 1, NULL, 0);
    ok(same3(nv_grad_live[0], blue.grad[0], 1.0f / 255.0f + 0.001f), "startup: the gradient also comes back from the file"); }

  free(file);
  if (failures) { printf("%d failure(s)\n", failures); return 1; }
  printf("tudo ok\n");
  return 0;
}
