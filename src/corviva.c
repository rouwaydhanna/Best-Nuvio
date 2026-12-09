// Live color: the highlight (and the background, the gradient and the ambient light) following the art
// of the title on stage. The reason for each piece is in corviva.h; here are
// the measurements.
#include "corviva.h"
#include "dados.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// --------------------------------------------------------------- color (OKLab)
//
// OKLab and not RGB for two calculations: the INTERPOLATION (blue -> orange in RGB
// goes through a muddy gray in the middle; in OKLab the lightness holds up) and
// the lightness/chroma LIMIT of the highlight, which in OKLab is a single coordinate
// instead of a calculation per channel.
static float linDeSrgb(float c) {
  return c <= 0.04045f ? c / 12.92f : powf((c + 0.055f) / 1.055f, 2.4f);
}
static float srgbDeLin(float c) {
  if (c <= 0.0f) return 0.0f;
  if (c >= 1.0f) return 1.0f;
  return c <= 0.0031308f ? c * 12.92f : 1.055f * powf(c, 1.0f / 2.4f) - 0.055f;
}
static void labDeLin(const float l3[3], float lab[3]) {
  float l = 0.4122214708f * l3[0] + 0.5363325363f * l3[1] + 0.0514459929f * l3[2];
  float m = 0.2119034982f * l3[0] + 0.6806995451f * l3[1] + 0.1073969566f * l3[2];
  float s = 0.0883024619f * l3[0] + 0.2817188376f * l3[1] + 0.6299787005f * l3[2];
  l = cbrtf(l); m = cbrtf(m); s = cbrtf(s);
  lab[0] = 0.2104542553f * l + 0.7936177850f * m - 0.0040720468f * s;
  lab[1] = 1.9779984951f * l - 2.4285922050f * m + 0.4505937099f * s;
  lab[2] = 0.0259040371f * l + 0.7827717662f * m - 0.8086757660f * s;
}
static void linDeLab(const float lab[3], float l3[3]) {
  float l = lab[0] + 0.3963377774f * lab[1] + 0.2158037573f * lab[2];
  float m = lab[0] - 0.1055613458f * lab[1] - 0.0638541728f * lab[2];
  float s = lab[0] - 0.0894841775f * lab[1] - 1.2914855480f * lab[2];
  l = l * l * l; m = m * m * m; s = s * s * s;
  l3[0] =  4.0767416621f * l - 3.3077115913f * m + 0.2309699292f * s;
  l3[1] = -1.2684380046f * l + 2.6097574011f * m - 0.3413193965f * s;
  l3[2] = -0.0041960863f * l - 0.7034186147f * m + 1.7076147010f * s;
}
void corviva_srgb_para_oklab(const float rgb[3], float lab[3]) {
  float l3[3] = { linDeSrgb(rgb[0]), linDeSrgb(rgb[1]), linDeSrgb(rgb[2]) };
  labDeLin(l3, lab);
}
void corviva_oklab_para_srgb(const float lab[3], float rgb[3]) {
  float l3[3];
  linDeLab(lab, l3);
  rgb[0] = srgbDeLin(l3[0]); rgb[1] = srgbDeLin(l3[1]); rgb[2] = srgbDeLin(l3[2]);
}
static float luminanciaRel(const float rgb[3]) {
  return 0.2126f * linDeSrgb(rgb[0]) + 0.7152f * linDeSrgb(rgb[1]) +
         0.0722f * linDeSrgb(rgb[2]);
}
float corviva_contraste(const float a[3], const float b[3]) {
  float ya = luminanciaRel(a) + 0.05f, yb = luminanciaRel(b) + 0.05f;
  return ya > yb ? ya / yb : yb / ya;
}

// L, C, h -> sRGB, lowering the chroma until it fits the gamut. A high-chroma OKLCh
// at a narrow hue (dark yellow, dark cyan) falls OUTSIDE sRGB, and
// channel-by-channel clamping would twist the hue — lowering the chroma preserves the hue and
// the lightness, which are the two things the eye checks.
static void lchParaSrgb(float L, float C, float h, float rgb[3]) {
  int k;
  for (k = 0; k < 60; k++) {
    float lab[3] = { L, C * cosf(h), C * sinf(h) }, l3[3];
    linDeLab(lab, l3);
    if ((l3[0] >= -0.001f && l3[0] <= 1.001f && l3[1] >= -0.001f &&
         l3[1] <= 1.001f && l3[2] >= -0.001f && l3[2] <= 1.001f) || C <= 0.0f) {
      rgb[0] = srgbDeLin(l3[0]); rgb[1] = srgbDeLin(l3[1]); rgb[2] = srgbDeLin(l3[2]);
      return;
    }
    C -= 0.005f;
    if (C < 0.0f) C = 0.0f;
  }
  { float lab[3] = { L, 0, 0 }; corviva_oklab_para_srgb(lab, rgb); }
}
static void lchDe(const float rgb[3], float *L, float *C, float *h) {
  float lab[3];
  corviva_srgb_para_oklab(rgb, lab);
  *L = lab[0]; *C = sqrtf(lab[1] * lab[1] + lab[2] * lab[2]); *h = atan2f(lab[2], lab[1]);
}

// THE HIGHLIGHT HAS TO FIT THE RULE THAT ALREADY EXISTS, and not get a rule
// of its own. The ink over the accent is ALWAYS WHITE when the accent is not white
// (ajustes_acento_tinta, the owner's rule of 21/09/2026), so the extracted color
// has to hold white text; and on the other side it is a focus ring over
// #0D0D0D, which below 3:1 disappears.
//
// THE BAND WAS TOO NARROW (L 0.50-0.57, chroma 0.12-0.16) and it was what the owner
// saw on the TV on 25/09: "the colors are too similar". With L locked within 7 hundredths
// every highlight had the same weight, and the skin orange and the dress red
// came out as cousins. Now L goes from 0.46 to 0.68 and chroma from 0.10 to 0.24, and what
// holds the text is the real calculation: white over the highlight at >= 3.2:1. It is
// WCAG's LARGE TEXT floor (3:1), with margin — the text over the accent is the
// button and focused-row label, 26-30 px at 1080p seen from 3 m, which is
// large text by the rule. The previous 4.5:1 condemned every highlight to being dark.
#define CV_L_MIN 0.50f
#define CV_L_MAX 0.68f
#define CV_C_MIN 0.10f
#define CV_C_MAX 0.24f
#define CV_TEXTO_MIN 3.2f
// BOTH contrast rules, in the real calculation (WCAG) and not in L: white
// text on top at >= 3.2:1 and the ring over #0D0D0D at >= 3:1. Together they ask for
// relative luminance between ~0.11 and ~0.28, and the loop walks L until it fits.
static void conferirContraste(float L, float C, float h, float saida[3]) {
  static const float branco[3] = { 1, 1, 1 }, fundo[3] = { 0.051f, 0.051f, 0.051f };
  int k;
  lchParaSrgb(L, C, h, saida);
  for (k = 0; k < 40 && corviva_contraste(saida, branco) < CV_TEXTO_MIN; k++) {
    L -= 0.01f; lchParaSrgb(L, C, h, saida);
  }
  for (k = 0; k < 40 && corviva_contraste(saida, fundo) < 3.0f; k++) {
    L += 0.01f; lchParaSrgb(L, C, h, saida);
  }
}
static void ajustarCor(const float bruto[3], float saida[3], float lMin, float lMax) {
  float L, C, h;
  lchDe(bruto, &L, &C, &h);
  if (L < lMin) L = lMin;
  if (L > lMax) L = lMax;
  // The bucket carries along the muted tone of the same hue (sand and the orange
  // sofa fall in the same bucket), and the average comes out grayer than the color the
  // eye sees in the art: +15% chroma gives back part of what the average took away.
  C *= 1.15f;
  if (C < CV_C_MIN) C = CV_C_MIN;
  if (C > CV_C_MAX) C = CV_C_MAX;
  conferirContraste(L, C, h, saida);
}

// THE BASE of the stylized mode: #0D0D0D (L ~0.16) with a breath of the art's hue.
// Chroma at most 0.032 and L 0.175: it is enough for the whole screen to read
// "midnight blue" or "wine" next to another, and little enough not to change the contrast of the
// grays that were calibrated one by one against #0D0D0D (see TEMA_ACENTO in
// ajustes.c) — the gray #8A8A8A drops from 5.5:1 to 5.1:1, still comfortable.
#define CV_BASE_L     0.175f
#define CV_BASE_C_MAX 0.032f
static void ajustarBase(const float bruto[3], float saida[3]) {
  float L, C, h;
  lchDe(bruto, &L, &C, &h);
  (void)L;
  C *= 0.35f;
  if (C > CV_BASE_C_MAX) C = CV_BASE_C_MAX;
  lchParaSrgb(CV_BASE_L, C, h, saida);
}

// THE LIGHT OF A REGION (immersive): the region's average, with the chroma boosted and the
// lightness in an "ambient light" band — dark enough for the
// white text on top to keep reading, light enough to see that it is
// light. The shader paints it with alpha <= 0.5, so what reaches the screen is half.
static void ajustarRegiao(const float bruto[3], float saida[3]) {
  float L, C, h;
  lchDe(bruto, &L, &C, &h);
  if (L < 0.34f) L = 0.34f;
  if (L > 0.58f) L = 0.58f;
  C *= 1.6f;
  if (C > 0.16f) C = 0.16f;
  lchParaSrgb(L, C, h, saida);
}

// ------------------------------------------------------------------ extraction
//
// 32x18 POINT GRID, and not the whole image: the texture already arrives reduced
// (a 1280x720 highlight has 920 thousand pixels), and 576 samples tell the dominant
// color just as well. Point and not area average: averaging over a
// block blurs the edge between two colors and creates a third tone that does not exist
// in the art.
//
// QUANTIZATION BY HUE AND BRIGHTNESS: 24 buckets of 15 degrees, each split into
// light and dark (luma 0.40). The hue decides the highlight; the partition exists
// for the gradient — the light-blue "catch me" over the navy blue of the "Prenda-me Se For Capaz"
// logo is the same hue at two brightnesses, and they are exactly the
// two colors the gradient has to have. k-means did not get in: several passes and
// seeds to answer a question that the histogram answers in one.
//
// The WEIGHT of each chromatic sample is the CHROMA SQUARED (the more colorful vote
// much more) times the proximity to a medium lightness. And, in a PHOTO
// (opaque art), the SKIN TONE votes with 12% of the weight: hue 8-42 degrees with
// medium saturation. That was the owner's defect on 25/09 — "Prenda-me Se For Capaz":
// white background, blue shirt, blue logo, and the button came out reddish-orange
// because DiCaprio's face and arms added up to more than the shirt. If the skin
// is the ONLY color in the art ("dominant by far"), the full weight comes back: better
// a skin orange than a default white on art that has only that.
//
// Out: transparent, nearly black (v < 0.14), gray (chroma < 0.10) — which
// also removes near-white. Fewer than 4% chromatic samples = B&W art,
// ok = 0 and whoever uses it swaps in the default highlight (or the title's other art).
//
// LOGO (art with >= 20% transparency) gets no skin discount: orange in a
// logo is brand, not a face.
//
// MEASURED COST: ~15 us per art on the Mac, no allocation (the grid is fixed, the size
// barely weighs). On the TV it runs on the decode thread, at low priority; the log
// `[cor] extracao: N us` gives the device's measurement.
#define CV_GX 32
#define CV_GY 18
#define CV_NB 24
#define CV_NC (CV_NB * 2)
typedef struct { float w, r, g, b, wc, rc, gc, bc; int n; } Celula;   // *c = no skin discount

static void mediaCel(const Celula *c, float out[3]) {
  float W = c->w > 1e-6f ? c->w : 1e-6f;
  out[0] = c->r / W; out[1] = c->g / W; out[2] = c->b / W;
}
static void pesoCheio(Celula *c) {
  c->w = c->wc; c->r = c->rc; c->g = c->gc; c->b = c->bc;
}
static int distMatiz(int a, int b) {
  int d = a > b ? a - b : b - a;
  return d > CV_NB / 2 ? CV_NB - d : d;
}

int corviva_extrair(const unsigned char *px, int w, int h, int pitch,
                    CorvivaPaleta *p) {
  Celula cel[CV_NC];
  float reg[4][3];
  int regN[4];
  int gx, gy, i, j, total = 0, transp = 0, crom = 0, pele = 0;
  float matizW[CV_NB], matizWc[CV_NB];
  if (!p) return 0;
  memset(p, 0, sizeof *p);
  for (i = 0; i < 3; i++) {
    p->acento[i] = 1.0f; p->base[i] = 0.051f;
    for (j = 0; j < 3; j++) p->grad[j][i] = 1.0f;
    for (j = 0; j < 4; j++) p->regiao[j][i] = 0.051f;
  }
  if (!px || w <= 0 || h <= 0 || pitch < w * 4) return 0;
  memset(cel, 0, sizeof cel); memset(reg, 0, sizeof reg); memset(regN, 0, sizeof regN);
  gx = w < CV_GX ? w : CV_GX;
  gy = h < CV_GY ? h : CV_GY;
  for (j = 0; j < gy; j++) {
    const unsigned char *ln = px + (size_t)((2 * j + 1) * h / (2 * gy)) * (size_t)pitch;
    for (i = 0; i < gx; i++) {
      const unsigned char *q = ln + (size_t)((2 * i + 1) * w / (2 * gx)) * 4;
      float r, g, b, mx, mn, c, v, hue, wt, luma;
      int k, faixa;
      if (q[3] < 200) { transp++; continue; }
      total++;
      r = q[0] * (1.0f / 255.0f); g = q[1] * (1.0f / 255.0f); b = q[2] * (1.0f / 255.0f);
      // Ambient light regions: thirds on the left, right, top and bottom.
      // Every opaque sample counts, gray included — the light of a gray sky is
      // gray, and inventing color there would be lying about the art.
      if (i * 3 < gx)      { reg[0][0] += r; reg[0][1] += g; reg[0][2] += b; regN[0]++; }
      if (i * 3 >= 2 * gx) { reg[1][0] += r; reg[1][1] += g; reg[1][2] += b; regN[1]++; }
      if (j * 3 < gy)      { reg[2][0] += r; reg[2][1] += g; reg[2][2] += b; regN[2]++; }
      if (j * 3 >= 2 * gy) { reg[3][0] += r; reg[3][1] += g; reg[3][2] += b; regN[3]++; }
      mx = r > g ? (r > b ? r : b) : (g > b ? g : b);
      mn = r < g ? (r < b ? r : b) : (g < b ? g : b);
      c = mx - mn; v = mx;
      if (v < 0.14f || c < 0.10f) continue;
      if (mx == r)      hue = (g - b) / c;
      else if (mx == g) hue = (b - r) / c + 2.0f;
      else              hue = (r - g) / c + 4.0f;
      if (hue < 0.0f) hue += 6.0f;
      k = (int)(hue * (CV_NB / 6.0f));
      if (k < 0) k = 0;
      if (k >= CV_NB) k = CV_NB - 1;
      luma = 0.299f * r + 0.587f * g + 0.114f * b;
      faixa = luma < 0.40f ? 1 : 0;
      wt = c * c * (1.0f - 1.1f * fabsf(v - 0.62f));
      if (wt < 0.005f) wt = 0.005f;
      { Celula *ce = &cel[k * 2 + faixa];
        float s = c / v, graus = hue * 60.0f, wp = wt;
        if (graus >= 8.0f && graus <= 42.0f && s >= 0.18f && s <= 0.64f && v >= 0.30f) {
          wp = wt * 0.12f; pele++;
        }
        ce->w += wp; ce->r += r * wp; ce->g += g * wp; ce->b += b * wp;
        ce->wc += wt; ce->rc += r * wt; ce->gc += g * wt; ce->bc += b * wt;
        ce->n++; }
      crom++;
    }
  }
  if (total < 8) return 0;
  p->transparente = transp * 5 >= (transp + total);     // >= 20% transparente
  if (p->transparente) {
    // Logo: no skin discount.
    for (i = 0; i < CV_NC; i++) pesoCheio(&cel[i]);
  }
  // Regions (valid even without color: gray becomes a weak gray light).
  for (i = 0; i < 4; i++) {
    float m[3] = { 0.051f, 0.051f, 0.051f };
    if (regN[i]) { m[0] = reg[i][0] / regN[i]; m[1] = reg[i][1] / regN[i]; m[2] = reg[i][2] / regN[i]; }
    ajustarRegiao(m, p->regiao[i]);
  }
  if (crom * 25 < total) return 0;   // < 4% cromatico: P&B
  for (i = 0; i < CV_NB; i++) {
    matizW[i] = cel[i * 2].w + cel[i * 2 + 1].w;
    matizWc[i] = cel[i * 2].wc + cel[i * 2 + 1].wc;
  }
  {
    int melhor = 0, usarCheio = 0, a, z, prim, seg = -1, ter = -1;
    float sc, melhorSc = -1.0f, W, bruto[3];
    for (i = 0; i < CV_NB; i++) {
      sc = matizW[i] + 0.5f * (matizW[(i + CV_NB - 1) % CV_NB] + matizW[(i + 1) % CV_NB]);
      if (sc > melhorSc) { melhorSc = sc; melhor = i; }
    }
    // Skin as the only color: the discount pushed everything below the floor. Back to the
    // full weight (the art has only that).
    if (melhorSc < 0.0025f * (float)total) {
      melhorSc = -1.0f;
      for (i = 0; i < CV_NB; i++) {
        sc = matizWc[i] + 0.5f * (matizWc[(i + CV_NB - 1) % CV_NB] + matizWc[(i + 1) % CV_NB]);
        if (sc > melhorSc) { melhorSc = sc; melhor = i; }
      }
      if (melhorSc < 0.0025f * (float)total) return 0;
      usarCheio = 1;
      for (i = 0; i < CV_NC; i++) pesoCheio(&cel[i]);
    }
    (void)usarCheio; (void)pele;
    a = (melhor + CV_NB - 1) % CV_NB; z = (melhor + 1) % CV_NB;
    W = cel[melhor*2].w + cel[melhor*2+1].w + 0.5f * (cel[a*2].w + cel[a*2+1].w + cel[z*2].w + cel[z*2+1].w);
    bruto[0] = (cel[melhor*2].r + cel[melhor*2+1].r + 0.5f * (cel[a*2].r + cel[a*2+1].r + cel[z*2].r + cel[z*2+1].r)) / W;
    bruto[1] = (cel[melhor*2].g + cel[melhor*2+1].g + 0.5f * (cel[a*2].g + cel[a*2+1].g + cel[z*2].g + cel[z*2+1].g)) / W;
    bruto[2] = (cel[melhor*2].b + cel[melhor*2+1].b + 0.5f * (cel[a*2].b + cel[a*2+1].b + cel[z*2].b + cel[z*2+1].b)) / W;
    ajustarCor(bruto, p->acento, CV_L_MIN, CV_L_MAX);

    // GRADIENT: up to three cells. The first is the heaviest of the winning hue
    // (or of its neighbors); the others, the heaviest ones that are ANOTHER color —
    // hue 2+ buckets away (30 degrees) or the same hue at the other brightness — and that
    // have at least 20% of the first's weight. Less than that is noise, and the
    // gradient invents the missing ones from the first.
    prim = melhor * 2;
    for (i = -1; i <= 1; i++) {
      int kk = (melhor + i + CV_NB) % CV_NB, f;
      for (f = 0; f < 2; f++) if (cel[kk * 2 + f].w > cel[prim].w) prim = kk * 2 + f;
    }
    // AND AT MOST 60 DEGREES (4 buckets) from the first: a gradient of
    // ANALOGOUS colors. The first contact sheet (25/09) had orange -> red
    // -> blue on "Batman" and gold -> blue on "Arrival" — two colors from the art,
    // yes, but the button became a flag. Complementary is left for the ambient light.
    for (i = 0; i < CV_NC; i++) {
      int dm = distMatiz(i / 2, prim / 2);
      if (i == prim || cel[i].w < 0.20f * cel[prim].w || dm > 4) continue;
      if (!(dm >= 2 || (dm <= 1 && (i & 1) != (prim & 1)))) continue;
      if (seg < 0 || cel[i].w > cel[seg].w) seg = i;
    }
    if (seg >= 0) for (i = 0; i < CV_NC; i++) {
      int d1 = distMatiz(i / 2, prim / 2), d2 = distMatiz(i / 2, seg / 2);
      if (i == prim || i == seg || cel[i].w < 0.12f * cel[prim].w || d1 > 4) continue;
      if (!((d1 >= 2 || (i & 1) != (prim & 1)) && (d2 >= 2 || (i & 1) != (seg & 1)))) continue;
      if (ter < 0 || cel[i].w > cel[ter].w) ter = i;
    }
    {
      float st[3][3], L[3], C, hh;
      int n = 0, x, y;
      mediaCel(&cel[prim], bruto); ajustarCor(bruto, st[n++], 0.44f, 0.70f);
      if (seg >= 0) { mediaCel(&cel[seg], bruto); ajustarCor(bruto, st[n++], 0.44f, 0.70f); }
      if (ter >= 0) { mediaCel(&cel[ter], bruto); ajustarCor(bruto, st[n++], 0.44f, 0.70f); }
      // WHAT IS MISSING IS INVENTED FROM THE FIRST: one lighter step and one
      // darker, with the hue rotated 10 degrees to each side — which is what the eye reads
      // as "the same color with light", and not as two colors.
      if (n < 3) {
        float L0, C0, h0, t2[3];
        lchDe(st[0], &L0, &C0, &h0);
        if (n == 1) {
          conferirContraste(L0 + 0.09f > 0.70f ? 0.70f : L0 + 0.09f, C0 * 0.95f, h0 - 0.17f, st[1]);
          n = 2;
        }
        conferirContraste(L0 - 0.10f < 0.40f ? 0.40f : L0 - 0.10f, C0, h0 + 0.17f, t2);
        memcpy(st[2], t2, sizeof t2);
        n = 3;
      }
      // From lightest to darkest: the gradient always runs from top-left
      // (light) to bottom-right (shadow).
      for (x = 0; x < 3; x++) { lchDe(st[x], &L[x], &C, &hh); }
      for (x = 0; x < 3; x++) for (y = x + 1; y < 3; y++) if (L[y] > L[x]) {
        float tl = L[x], tc[3];
        L[x] = L[y]; L[y] = tl;
        memcpy(tc, st[x], sizeof tc); memcpy(st[x], st[y], sizeof tc); memcpy(st[y], tc, sizeof tc);
      }
      memcpy(p->grad, st, sizeof st);
    }

    // The BASE comes from the most POPULOUS cell (count, not weight): the highlight is the
    // color that jumps out of the art, the background is the one the art HAS most of (the blue of the sky
    // behind the red coat). Chroma proportional to how much of the art is colored.
    { int povo = 0; float f, cc, hh2, Lb, lab[3];
      // A cell that is almost only SKIN does not count as a background: in the owner's photo the face
      // added up to more samples than the shirt, and the base came out brown under a blue
      // button. Only what kept at least half its weight after the discount counts.
      for (i = 1; i < CV_NC; i++) {
        int bom = cel[i].w * 2.0f >= cel[i].wc, bomP = cel[povo].w * 2.0f >= cel[povo].wc;
        if ((bom && !bomP) || (bom == bomP && cel[i].n > cel[povo].n)) povo = i;
      }
      mediaCel(&cel[povo], bruto);
      f = (float)crom / (float)total;
      lchDe(bruto, &Lb, &cc, &hh2);
      cc *= f < 0.5f ? f * 2.0f : 1.0f;
      lab[0] = Lb; lab[1] = cc * cosf(hh2); lab[2] = cc * sinf(hh2);
      corviva_oklab_para_srgb(lab, bruto);
      ajustarBase(bruto, p->base); }
  }
  p->ok = 1;
  return 1;
}

// -------------------------------------------------------------- memory
//
// 256 arts, simple ring (the oldest leaves). Key = FNV-1a of the url. Only
// FULL-SCREEN arts and LOGOS go through here (tex_cache.c only records what
// was requested at the highlight cap or has transparency), so 256 is hours of
// browsing.
#define CV_TAB 256
typedef struct { unsigned int h; CorvivaPaleta p; } Entrada;
static Entrada tab[CV_TAB];
static int tabProx;
static volatile int trava;
static int sujo;
static void travar(void) { while (__sync_lock_test_and_set(&trava, 1)) { } }
static void soltar(void) { __sync_lock_release(&trava); }

static unsigned int hashDe(const char *s) {
  unsigned int h = 2166136261u;
  if (!s) return 0;
  while (*s) { h ^= (unsigned char)*s++; h *= 16777619u; }
  return h ? h : 1u;   // 0 e "nenhuma"
}

static void guardar(unsigned int h, const CorvivaPaleta *p) {
  int i;
  for (i = 0; i < CV_TAB; i++) if (tab[i].h == h) { tab[i].p = *p; return; }
  tab[tabProx].h = h; tab[tabProx].p = *p;
  tabProx = (tabProx + 1) % CV_TAB;
}

void corviva_anotar(const char *chave, const CorvivaPaleta *p) {
  unsigned int h = hashDe(chave);
  if (!h || !p || !chave[0]) return;
  travar();
  guardar(h, p);
  sujo = 1;
  soltar();
}

static int buscar(unsigned int h, CorvivaPaleta *p) {
  int i, achou = 0;
  if (!h) return 0;
  travar();
  for (i = 0; i < CV_TAB; i++) if (tab[i].h == h) { *p = tab[i].p; achou = 1; break; }
  soltar();
  return achou;
}

int corviva_paleta(const char *chave, CorvivaPaleta *p) {
  return p && chave && chave[0] && buscar(hashDe(chave), p);
}

// ------------------------------------------------------------- quem manda
static unsigned int pedidoH, pedidoLogoH;   // the highest-priority requests OF THIS frame
static int pedidoPrio, pedidoLogoPrio;
static unsigned int pendH, pendLogoH;       // what is requested, waiting to settle
static double pendDesde;
static unsigned int cenaH, cenaLogoH;       // o titulo cuja cor vale agora
static CorvivaPaleta cena, cenaLogo;
static int temCena, temLogo;
static double relogio;                      // ms, summing the loop's dt
static double ultGravacao = -1e9;

// 150 ms still before switching: whoever scrolls the highlight fast passes through a
// title every ~120 ms (TV key repeat), and each of them would change the
// color of the whole screen.
#define CV_ASSENTAR_MS 150.0
// 450 ms, smooth exit (cubic). The highlight's crossfade takes ~400 ms: the color
// arrives together with the art, not before and not much after.
#define CV_DURACAO_S   0.45f

void corviva_definir(const char *chave, int prioridade) {
  if (!chave || !chave[0] || prioridade <= pedidoPrio) return;
  pedidoH = hashDe(chave);
  pedidoPrio = prioridade;
}
void corviva_definir_logo(const char *chave, int prioridade) {
  if (!chave || !chave[0] || prioridade <= pedidoLogoPrio) return;
  pedidoLogoH = hashDe(chave);
  pedidoLogoPrio = prioridade;
}

// ----------------------------------------------------------------- motion
//
// NINE COLORS move together, all in OKLab: highlight, base, the three gradient
// stops and the four region lights. Plus the ambient light's strength, which is a
// single number (it fades in and out with the immersive mode).
#define CV_NCOR 9
static const float BRANCO[3] = { 1.0f, 1.0f, 1.0f };
// NV_COR_FUNDO. Not const since 1.6: "Fundo preto (OLED)" makes it true black.
static float FUNDO[3]  = { 0.051f, 0.051f, 0.051f };
static int fundoOled;
void corviva_fundo_oled(int ligado) { fundoOled = ligado ? 1 : 0; }
float nv_cor_fundo_viva[3] = { 0.051f, 0.051f, 0.051f };
float nv_acento_viva[3] = { 1.0f, 1.0f, 1.0f };
float nv_grad_viva[3][3] = { { 1, 1, 1 }, { 1, 1, 1 }, { 1, 1, 1 } };
int   nv_grad_ativo;
float nv_ambiente_viva[4][3];
float nv_ambiente_forca;
float nv_tempo_viva;
static float deL[CV_NCOR][3], paraL[CV_NCOR][3];   // OKLab
static float alvo[CV_NCOR][3];                     // sRGB
static float deForca, paraForca, alvoForca = -1.0f;
static int alvoGrad;
static float t = 1.0f;
static int iniciado, retargets;

static float *corAtual(int i) {
  if (i == 0) return nv_acento_viva;
  if (i == 1) return nv_cor_fundo_viva;
  if (i < 5)  return nv_grad_viva[i - 2];
  return nv_ambiente_viva[i - 5];
}

void corviva_acento(float *r, float *g, float *b) {
  if (r) *r = nv_acento_viva[0];
  if (g) *g = nv_acento_viva[1];
  if (b) *b = nv_acento_viva[2];
}
int corviva_retargets(void) { return retargets; }

void corviva_quadro(float dt, int modo, int usarLogo, int reduzido) {
  float novo[CV_NCOR][3], forca;
  int k, grad, fonteOk;
  const CorvivaPaleta *fonte;
  if (dt < 0.0f) dt = 0.0f;
  relogio += (double)dt * 1000.0;
  nv_tempo_viva = reduzido ? 0.0f : (float)(relogio / 1000.0);

  // The request from the frame that JUST finished drawing becomes the pending one.
  if (pedidoPrio) {
    if (pedidoH != pendH) { pendH = pedidoH; pendDesde = relogio; }
    pendLogoH = (pedidoLogoPrio == pedidoPrio) ? pedidoLogoH : 0;
  }
  pedidoPrio = 0; pedidoLogoPrio = 0;
  if (pendH && pendH != cenaH && relogio - pendDesde >= CV_ASSENTAR_MS) {
    CorvivaPaleta p;
    // No palette yet (the art has not finished decoding): wait, with the previous
    // color standing. As soon as the decode thread records it, this test passes.
    if (buscar(pendH, &p)) {
      cenaH = pendH; cena = p; temCena = 1;
      cenaLogoH = 0; temLogo = 0;
      travar(); sujo = 1; soltar();
    }
  }
  // The LOGO arrives later (url resolved by the session, own decode): it follows the
  // title on stage and is looked up every frame until it shows up — a search over 256
  // integers, only while it is missing.
  if (cenaH && cenaH == pendH && pendLogoH != cenaLogoH) {
    cenaLogoH = pendLogoH; temLogo = 0;
    travar(); sujo = 1; soltar();
  }
  if (cenaLogoH && !temLogo) temLogo = buscar(cenaLogoH, &cenaLogo);

  // THE COLOR SOURCE: the logo, when the setting asks for it and it has color (a white
  // or black logo has none, and then the art counts); otherwise the art.
  fonte = (usarLogo && temLogo && cenaLogo.ok) ? &cenaLogo : &cena;
  fonteOk = modo != CORVIVA_DESLIGADA && temCena && fonte->ok;
  if (!fonteOk && modo != CORVIVA_DESLIGADA && temLogo && cenaLogo.ok) {
    fonte = &cenaLogo; fonteOk = 1;   // arte P&B com logo colorido
  }
  { float b = fundoOled ? 0.0f : 0.051f;
    FUNDO[0] = FUNDO[1] = FUNDO[2] = b; }
  memcpy(novo[0], fonteOk ? fonte->acento : BRANCO, sizeof novo[0]);
  memcpy(novo[1], (fonteOk && modo >= CORVIVA_ESTILIZADA && cena.ok) ? cena.base : FUNDO, sizeof novo[1]);
  // OLED: an art-tinted background keeps its hue but sits much closer to black.
  if (fundoOled && fonteOk && modo >= CORVIVA_ESTILIZADA && cena.ok)
    for (k = 0; k < 3; k++) novo[1][k] *= 0.45f;
  for (k = 0; k < 3; k++) memcpy(novo[2 + k], fonteOk ? fonte->grad[k] : BRANCO, sizeof novo[0]);
  for (k = 0; k < 4; k++) memcpy(novo[5 + k], temCena ? cena.regiao[k] : FUNDO, sizeof novo[0]);
  grad = fonteOk && modo >= CORVIVA_GRADIENTE;
  forca = (modo == CORVIVA_IMERSIVA && temCena) ? 1.0f : 0.0f;

  if (memcmp(novo, alvo, sizeof alvo) || forca != alvoForca || !iniciado) {
    memcpy(alvo, novo, sizeof alvo);
    for (k = 0; k < CV_NCOR; k++) {
      corviva_srgb_para_oklab(corAtual(k), deL[k]);
      corviva_srgb_para_oklab(alvo[k], paraL[k]);
    }
    deForca = nv_ambiente_forca; paraForca = forca; alvoForca = forca;
    // First frame (startup color) and reduced animations: no transition.
    t = (!iniciado || reduzido) ? 1.0f : 0.0f;
    if (iniciado) retargets++;
    iniciado = 1;
    if (t >= 1.0f) {
      for (k = 0; k < CV_NCOR; k++) memcpy(corAtual(k), alvo[k], sizeof alvo[k]);
      nv_ambiente_forca = paraForca;
    }
  }
  // The gradient turns ON at the start of the transition and OFF at the end: during it
  // the stops move together with the highlight, so turning it on early shows no jump.
  if (grad) nv_grad_ativo = 1;
  alvoGrad = grad;
  if (t < 1.0f) {
    float e, u;
    t += dt / CV_DURACAO_S;
    if (reduzido || t > 1.0f) t = 1.0f;
    u = 1.0f - t;
    e = 1.0f - u * u * u;
    for (k = 0; k < CV_NCOR; k++) {
      if (t >= 1.0f) { memcpy(corAtual(k), alvo[k], sizeof alvo[k]); continue; }
      { float l[3] = { deL[k][0] + (paraL[k][0] - deL[k][0]) * e,
                       deL[k][1] + (paraL[k][1] - deL[k][1]) * e,
                       deL[k][2] + (paraL[k][2] - deL[k][2]) * e };
        corviva_oklab_para_srgb(l, corAtual(k)); }
    }
    nv_ambiente_forca = deForca + (paraForca - deForca) * e;
  }
  if (t >= 1.0f) nv_grad_ativo = alvoGrad;
}

// ------------------------------------------------------------- corviva.txt
//
// Text and not binary, like every data file in this app: you can open it over
// ssh and read it. "light" (dados_gravar_leve): it is a re-obtainable cache, and on Tizen the
// flush to IndexedDB can wait for the long clock. Format 2 (25/09):
// "p" + hash + ok + transparent + the nine colors; format 1 lines are
// ignored (it is a cache: the art redoes the palette on the next decode).
static void corHex(const float c[3], char *d) {
  snprintf(d, 7, "%02x%02x%02x", (int)(c[0] * 255.0f + 0.5f),
           (int)(c[1] * 255.0f + 0.5f), (int)(c[2] * 255.0f + 0.5f));
}
static int lerHex(const char *s, float c[3]) {
  unsigned v;
  if (sscanf(s, "%6x", &v) != 1) return 0;
  c[0] = ((v >> 16) & 255) / 255.0f; c[1] = ((v >> 8) & 255) / 255.0f; c[2] = (v & 255) / 255.0f;
  return 1;
}

void corviva_carregar(void) {
  char *txt = dados_ler("corviva.txt"), *p, *fim;
  unsigned int atual = 0, atualLogo = 0;
  int n = 0;
  if (!txt) return;
  for (p = txt; *p; p = fim) {
    char c[9][8];
    unsigned h, h2 = 0; int ok, tr, lidos;
    fim = strchr(p, '\n');
    if (!fim) fim = p + strlen(p); else *fim++ = 0;
    if ((lidos = sscanf(p, "cena %x %x", &h, &h2)) >= 1) { atual = h; atualLogo = lidos == 2 ? h2 : 0; continue; }
    if (sscanf(p, "p %x %d %d %7s %7s %7s %7s %7s %7s %7s %7s %7s", &h, &ok, &tr,
               c[0], c[1], c[2], c[3], c[4], c[5], c[6], c[7], c[8]) == 12 && h) {
      CorvivaPaleta pal;
      int k, bom = 1;
      memset(&pal, 0, sizeof pal);
      pal.ok = ok ? 1 : 0; pal.transparente = tr ? 1 : 0;
      bom &= lerHex(c[0], pal.acento);
      bom &= lerHex(c[1], pal.base);
      for (k = 0; k < 3; k++) bom &= lerHex(c[2 + k], pal.grad[k]);
      for (k = 0; k < 4; k++) bom &= lerHex(c[5 + k], pal.regiao[k]);
      if (!bom) continue;
      travar(); guardar(h, &pal); soltar();
      n++;
    }
  }
  free(txt);
  if (atual) {
    CorvivaPaleta pal;
    if (buscar(atual, &pal)) { cenaH = pendH = atual; cena = pal; temCena = 1; }
    if (atualLogo && buscar(atualLogo, &cenaLogo)) { cenaLogoH = pendLogoH = atualLogo; temLogo = 1; }
  }
  printf("[cor] %d paleta(s) de corviva.txt%s\n", n, temCena ? ", com a ultima cena" : "");
  fflush(stdout);
}

void corviva_gravar_se_preciso(int forcar) {
  static char buf[CV_TAB * 80 + 64];
  size_t w = 0;
  int i, k;
  if (!sujo) return;
  if (!forcar && relogio - ultGravacao < 20000.0) return;
  ultGravacao = relogio;
  w += (size_t)snprintf(buf + w, sizeof buf - w, "cena %08x %08x\n", cenaH, cenaLogoH);
  travar();
  // From oldest to newest, so the ring comes back in the same order.
  for (k = 0; k < CV_TAB; k++) {
    const Entrada *e = &tab[(tabProx + k) % CV_TAB];
    char c[9][8];
    int j;
    if (!e->h) continue;
    corHex(e->p.acento, c[0]); corHex(e->p.base, c[1]);
    for (j = 0; j < 3; j++) corHex(e->p.grad[j], c[2 + j]);
    for (j = 0; j < 4; j++) corHex(e->p.regiao[j], c[5 + j]);
    i = snprintf(buf + w, sizeof buf - w, "p %08x %d %d %s %s %s %s %s %s %s %s %s\n",
                 e->h, e->p.ok, e->p.transparente,
                 c[0], c[1], c[2], c[3], c[4], c[5], c[6], c[7], c[8]);
    if (i < 0 || (size_t)i >= sizeof buf - w) break;
    w += (size_t)i;
  }
  sujo = 0;
  soltar();
  dados_gravar_leve("corviva.txt", buf);
}

void corviva_zerar(void) {
  int k;
  travar();
  memset(tab, 0, sizeof tab); tabProx = 0; sujo = 0;
  soltar();
  pedidoH = pendH = cenaH = pedidoLogoH = pendLogoH = cenaLogoH = 0;
  pedidoPrio = pedidoLogoPrio = 0; temCena = temLogo = 0;
  relogio = 0; pendDesde = 0; ultGravacao = -1e9;
  memcpy(nv_acento_viva, BRANCO, sizeof nv_acento_viva);
  memcpy(nv_cor_fundo_viva, FUNDO, sizeof nv_cor_fundo_viva);
  for (k = 0; k < 3; k++) memcpy(nv_grad_viva[k], BRANCO, sizeof BRANCO);
  for (k = 0; k < 4; k++) memcpy(nv_ambiente_viva[k], FUNDO, sizeof FUNDO);
  memset(alvo, 0, sizeof alvo);
  nv_ambiente_forca = 0; alvoForca = -1.0f; nv_grad_ativo = 0; alvoGrad = 0;
  t = 1.0f; iniciado = 0; retargets = 0;
}
