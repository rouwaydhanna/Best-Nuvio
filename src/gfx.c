#include "gfx.h"
#include "tex_cache.h"
#include <SDL2/SDL.h>
#include "layout.h"
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "anim.h"
#include "live_color.h"

// One program per mode, and the uniforms of each: the locations do NOT coincide
// between programs, so storing only one set would return garbage in the second
// shader that used the same variable.
typedef struct {
  GLuint prog;
  GLint rect, screen, tex, focus, pair, radius, color, asp, texAsp, forceCover, border, sweep, drift, slide, over, bg,
        grad0, grad1, grad2, time_, reg0, reg1, reg2, reg3, leaks, lit, acc, deep;
  GLint alt;     // uAlt: height of the rect in target pixels (the 1 px ramp of the SDF)
  GLint margin;  // VS's uMargem: 1 px of slack on the quad of the SDF modes
  float altCurrent, marginCurrent;  // the last value sent: only calls GL if it changes
} Program;
static Program progs[GFX_NMODES];
static int progCurrent = -1;
// Aspect ratio of the current texture, for "cover". It is global because drawing is
// immediate: whoever calls sets it before each textured rect.
float gfx_tex_aspect_current = 0.0f;
float gfx_card_force_cover_current = 0.0f;
// 1 = draw the light rim that marks the focused poster; 0 = do not draw.
// It lives here, and not in a gfx_rect parameter, for the same reason as the texture
// aspect: there are dozens of calls and the answer is the same for all of them within the
// same frame. Whoever sets it is the screen, from the person's setting.
float gfx_border_focus_current = 1.0f;
// Offset of the specular strip of the focused poster (reveal.h): 0 = at the
// resting place. Same regime as the rim: global, and whoever touches it returns it to 0.
float gfx_sweep_current = 0.0f;
float gfx_drift_current[3] = { 0.0f, 0.0f, 0.0f };
float gfx_slide_current[3] = { 0.0f, 0.0f, 0.0f };
float gfx_over_current[2][4];
float gfx_opacity_group = 1.0f;
float gfx_light_current[3][3] = { { 1, 1, 1 }, { 0.6f, 0.6f, 0.6f }, { 0, 0, 0 } };
// Real size of the screen target (on retina, larger than 1920x1080). Stored here
// because every return from an FBO needs to restore the viewport with it.
static int screenW = (int)NV_SCREEN_W, screenH = (int)NV_SCREEN_H;
void gfx_size_target(int w, int h) { screenW = w; screenH = h; }

static GLuint snapFbo = 0, snapTex = 0;
static int snapW = 0, snapH = 0;
// The screen target stored while drawing goes to the snapshot: gfx_crop
// converts layout to pixels by the size of the TARGET, and with the screen's the clip
// of a row landed in the wrong place of the FBO.
static int snapScreenW = 0, snapScreenH = 0, snapActive = 0;
// It is the target that was bound before: goes back to IT, and not to 0. Same
// discipline as gfx_blurred — whoever draws the screen into an FBO (the
// capture tests with a hidden window) does not lose the target in the middle of the frame.
static GLint snapFboAnt = 0, snapVpAnt[4];
// Two targets: the Gaussian blur is separable, so one pass writes to the
// second and the other goes back to the first.
static GLuint borFbo[6] = {0}, borTex[6] = {0};
static int borW = 0, borH = 0;

static const char *VS =
  NV_GLSL_PREFIX
  // POSITIONS IN HIGHP. The prefix sets mediump for every shader, and on the
  // TV's Mali a mediump vertex shader computes in fp16: a 2300 px wide picture
  // (the screensaver's zoom) only has steps of 2 px in uRect and in p, so a
  // slow zoom/pan moved in visible 1-2 px jumps ("still not smooth", 1.6.7).
  // Desktop GL ignores precision, so the preview never showed it.
  "#ifdef GL_ES\n"
  "precision highp float;\n"
  "#endif\n"
  "attribute vec2 aPos;\n"
  "uniform vec4 uRect;\n"
  "uniform vec2 uTela;\n"
  // 1 PX MARGIN IN THE SDF MODES. The quad was the rect itself, so everything
  // the SDF painted with d > 0 fell outside it and was clipped: the outer half of
  // the edge ramp vanished on the straight sides (the edge came out hard, with a pixel
  // step when the rect moves by a fraction) and the GFX_RING, which was centered on the
  // edge, lost the outer half of the stroke on the straight sides and kept it at
  // the corners — 1 px stroke on the straight and 2 px on the curve, the "broken" outline.
  // With the margin the whole ramp fits in the quad; vUv stays 0..1 IN THE RECT (the
  // margin comes out with vUv slightly outside that, and the SDF gives coverage 0 there).
  // uMargem is 0 in the non-SDF modes (text, icons, ramps) and in the
  // sharp-cornered rectangle (radius 0), which stay the same — see gfx_rect.
  // An empty or inverted rect does not grow: the division below must not see zero.
  "uniform float uMargem;\n"
  "varying highp vec2 vUv;\n"
  "void main(){\n"
  "  vec2 e = (aPos * 2.0 - 1.0) * uMargem * step(0.5, min(uRect.z, uRect.w));\n"
  "  vUv = aPos + e / max(uRect.zw, vec2(0.5));\n"
  "  vec2 p = uRect.xy + aPos * uRect.zw + e;\n"
  "  gl_Position = vec4(p.x/uTela.x*2.0-1.0, 1.0-p.y/uTela.y*2.0, 0.0, 1.0);\n"
  "}\n";

// The SDF corrects by the rect's aspect ratio (uAspect), otherwise the corner of a
// landscape card comes out oval.
// ONE PROGRAM PER MODE. Before, this was a single shader with a `uniform int
// uModo` and eight paths. Even with the if being coherent for the whole draw,
// the GPU reserves registers for the shader's WORST path, and fewer
// free registers means fewer fragments in flight at once — the
// Mali-G71 of this TV delivered ~40fps with only two full-screen layers.
// With a lean program per mode each draw uses only what it needs.
static const char *FS_HEAD =
  NV_GLSL_PREFIX
  "#ifdef GL_FRAGMENT_PRECISION_HIGH\n"
  "varying highp vec2 vUv;\n"
  "#else\n"
  "varying mediump vec2 vUv;\n"
  "#endif\n"
  "uniform sampler2D uTex;\n"
  "uniform float uFoco;\n"
  "uniform float uBorda;\n"
  "uniform float uVarre;\n"
  "uniform vec2  uPar;\n"
  "uniform float uRaio;\n"
  "uniform vec4  uCor;\n"
  "uniform float uAspect;\n"
  "uniform float uTexAsp;   // w/h da TEXTURA; 0 = nao ajustar\n"
  "uniform float uForceCover;\n"
  // THE PAGE BACKGROUND COLOR, for the ramps that dissolve the art into it
  // (featured, full featured, detail). It was a hardcoded vec3(0.051) in each one;
  // with the stylized dynamic theme the background is tinted (layout.h,
  // NV_COLOR_BG_R), and a hardcoded ramp would leave a seam where the art ends.
  "uniform vec3  uFundo;\n"
  // Live color: gradient stops, clock, region lights and the "leak" of the
  // ramps (immersive: the art fades out in alpha instead of merging into the background,
  // and what shows behind is the ambient light). Each program only actually declares
  // what it uses — the rest disappears at link time and returns -1.
  "uniform vec3  uGrad0;\n"
  "uniform vec3  uGrad1;\n"
  "uniform vec3  uGrad2;\n"
  "uniform float uTempo;\n"
  "uniform vec3  uReg0;\n"
  "uniform vec3  uReg1;\n"
  "uniform vec3  uReg2;\n"
  "uniform vec3  uReg3;\n"
  "uniform float uVaza;\n"
  // GRADIENT DITHER (25/09/2026, owner's photo: "the gradient looks hard").
  //
  // MEASURED on the C9's framebuffer capture (Mali-G71, R8G8B8A8): the light in the
  // corner of the Categories drawer rises from (18,18,20) to (23,28,33) in 43 bands
  // of 1/255, ~10 px each; the preview panel's light, (20,20,22)->(21,21,24)
  // in bands of up to 171 px. The step is ALWAYS 1/255 — never 2 within one
  // ramp —, so it is not shader precision nor a 16-bit surface: it is the
  // framebuffer's 8 bits in a dark, low-contrast gradient, which the OLED
  // shows as contouring. Remedy: half-step noise before quantizing.
  //
  // The noise goes INTO THE COLOR, divided by alpha. With the
  // SRC_ALPHA/ONE_MINUS_SRC_ALPHA blend the result is c*a + dst*(1-a): adding n/a to
  // c shifts the final pixel by exactly n, without knowing the destination. Noise in
  // alpha would not do — the shift would be n*|c-dst|, different per channel and
  // almost null on a veil over a dark background. The clamp limits the shift to what is
  // physically possible ([-c*a, (1-c)*a]): on a black veil the noise only lightens,
  // which still undoes the contouring. Opaque (a = 1) is pure noise.
  //
  // Noise: interleaved gradient noise (Jimenez) over gl_FragCoord, still in
  // time — temporal noise would shimmer. It needs highp (the fract of 52.98*x
  // in fp16 becomes a pattern); without highp, Bayer 4x4, exact in fp16. Cost: ~6 ALU.
  "#if defined(GL_FRAGMENT_PRECISION_HIGH) || !defined(GL_ES)\n"
  "float nv_ruido(){\n"
  "  highp float f = fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715)));\n"
  "  return fract(52.9829189 * f);\n"
  "}\n"
  "#else\n"
  "float nv_bayer2(vec2 a){ a = floor(a); return fract(dot(a, vec2(0.5, a.y * 0.75))); }\n"
  "float nv_ruido(){\n"
  "  vec2 p = mod(gl_FragCoord.xy, 4.0);\n"
  "  return nv_bayer2(p * 0.5) * 0.25 + nv_bayer2(p) + 0.03125;\n"
  "}\n"
  "#endif\n"
  "vec4 nv_dither(vec3 c, float a){\n"
  "  float n = (nv_ruido() - 0.5) * (1.0 / 255.0);\n"
  "  return vec4(clamp(c + n / max(a, 0.004), 0.0, 1.0), a);\n"
  "}\n"
  // uAlt = height of the rect in TARGET PIXELS. The SDF measures in fraction of the height,
  // so 1 px there is 1/uAlt; it is what keeps the edge ramp at 1 px at
  // any size (see border() in FS_SDF).
  "uniform float uAlt;\n"
  "#ifdef GL_FRAGMENT_PRECISION_HIGH\n"
  "#define NV_HP highp\n"
  "#else\n"
  "#define NV_HP mediump\n"
  "#endif\n";

// Rounded-rectangle SDF, corrected by the aspect ratio — without the correction the
// corner of a landscape card comes out oval.
//
// p AND q IN highp (where the GPU has it): the parameter was mediump and lowered the highp
// vUv to fp16 on entry. fp16 has 11 mantissa bits: on a card of
// 1500x900 p.x moves in steps of 1/2048 of the height, and the edge position
// errs by up to 0.4 px (simulated in fp16; 0.3 px on a Settings row of
// 1200x96, 0.1 px on a pill) — with a 1 px ramp that is a shaky edge. q =
// |p| - b is small near the edge, so from there on mediump is enough: only
// the two lines pay for highp (simulated error afterwards: 0.02 px).
//
// border(d) is the coverage with a ONE-PIXEL ramp centered on the edge. It was
// smoothstep(0.006,-0.006,d): 1.2% of the HEIGHT, which on a 56 px pill gives
// 0.7 px (jagged tips) and on a 900 px panel gives 11 px (blurry
// edge). A linear clamp over the distance in pixels is the textbook SDF
// antialiasing, and costs less than the smoothstep.
static const char *FS_SDF =
  "float sdf(NV_HP vec2 uv, float r, float asp){\n"
  "  NV_HP vec2 p = (uv - 0.5) * vec2(asp, 1.0);\n"
  "  NV_HP vec2 qh = abs(p) - (vec2(0.5*asp, 0.5) - r);\n"
  "  vec2 q = qh;\n"
  "  return min(max(q.x,q.y),0.0) + length(max(q,0.0)) - r;\n"
  "}\n"
  "float borda(float d){ return clamp(0.5 - d * uAlt, 0.0, 1.0); }\n";

// "cover": crops the excess instead of deforming the art.
// uDrift (living artwork, gfx.h): zoom and pan of the ART only, applied to the
// sampling, so the ramps painted by the same shader stay where they are.
static const char *FS_COVER =
  "uniform vec3 uDrift;\n"
  "vec2 cover(vec2 uv){\n"
  "  uv = (uv - 0.5) * (1.0 - uDrift.z) + 0.5 + uDrift.xy;\n"
  "  if (uTexAsp <= 0.0) return uv;\n"
  "  float ra = uAspect / uTexAsp;\n"
  "  if (ra > 1.0) uv.y = (uv.y - 0.5) / ra + 0.5;\n"
  "  else          uv.x = (uv.x - 0.5) * ra + 0.5;\n"
  "  return uv;\n"
  "}\n";

// The eclipse modes: how much of the quad is the eye, as numbers and as shader text.
#define ECL_EXT      3.6f    // the eye's quad, in radii (its light reaches 1.75)
#define ECL_EXT_GL   "3.6"
#define ECL_BEAD     4.0f
#define ECL_BEAD_GL  "4.0"
#define ECL_EDGE     48.0f   // px of light around a card, at most
#define ECL_EDGE_GL  "48.0"
#define FILM_EYE     3.2f    // half of the player's eye's quad, in radii
#define FILM_EYE_GL  "3.2"
#define FILM_RING    1.62f   // the same for the pause screen's ring
#define FILM_RING_GL "1.62"
static const char *FS_BODY[GFX_NMODES] = {
  // GFX_CARD — art with corners and specular on focus
  "void main(){\n"
  "  float d = sdf(vUv, uRaio, uAspect);\n"
  "  float m = borda(d);\n"
  "  if (m <= 0.001) discard;\n"
  // COVER BECOMES CONTAIN when the art strays far from the frame (issue #89):
  // a catalog like Xperience declares a landscape row but serves the usual
  // portrait poster — cover on a 16:9 card cut ~60% of the height. Here
  // the sampling opens on the opposite axis and the strip gets the skeleton's color,
  // the same as the empty card. Within +/-25% of aspect ratio it stays cover.
  "  float ra = uAspect / max(uTexAsp, 0.01);\n"
  "  float contem = (uForceCover < 0.5 && uTexAsp > 0.05 && (ra < 0.80 || ra > 1.25)) ? 1.0 : 0.0;\n"
  "  vec2 uv = cover(vUv);\n"
  "  if (contem > 0.5) {\n"
  "    uv = vUv;\n"
  "    if (ra > 1.0) uv.x = (uv.x - 0.5) * ra + 0.5;\n"
  "    else          uv.y = (uv.y - 0.5) / ra + 0.5;\n"
  "  }\n"
  // The poster parallax was removed. The old 3% inner zoom (5.5%
  // on focus) still cut off printed text and badges near the top of the poster.
  // The frame already grows in the layout when that is the chosen focus style.
  "  uv += uPar;\n"
  "  vec3 cor = (contem > 0.5 && (uv.x < 0.0 || uv.x > 1.0 || uv.y < 0.0 || uv.y > 1.0))\n"
  "    ? vec3(0.173)\n"
  "    : texture2D(uTex, clamp(uv, 0.0, 1.0)).rgb;\n"
  "  if (uFoco > 0.004) {\n"
  // uVarre = the LIGHT ENTERING (reveal.h): the strip is born outside the
  // lower left corner and slides to rest; at 0 it is the usual specular.
  // A bit stronger while it moves, so the eye follows the pass.
  "    float e = (dot(vUv-0.5, vec2(0.5029,-0.8644)) + uPar.x*3.0 + uVarre) * 3.0;\n"
  "    cor += exp(-e*e) * (0.16 + 0.10*min(abs(uVarre),1.0)) * uFoco;\n"
  "    cor *= (0.80 + 0.20*uFoco);\n"
  // THE RIM IS OPTIONAL (Settings > Border on the focused poster). The rest of the
  // focus block stays: the focused poster is still lighter and has the
  // specular, so turning off the border does not leave the focus invisible.
  "    cor += smoothstep(0.010,0.0,abs(d)) * uFoco * 0.35 * uBorda;\n"
  "  } else cor *= 0.80;\n"
  // OPTIONAL TINT in uCor.rgb (1.6 dimming of unfocused cards): (0,0,0), the
  // value every caller passed before, means "no tint". Multiplying here costs
  // nothing; the old dark veil was a SECOND full-card quad per card.
  "  if (uCor.r + uCor.g + uCor.b > 0.001) cor *= uCor.rgb;\n"
  "  gl_FragColor = vec4(cor, m * uCor.a);\n"
  "}\n",

  // GFX_SHADOW — mancha difusa atras do item em foco
  "void main(){\n"
  "  float d = sdf(vUv, uRaio, uAspect);\n"
  // SPOT WITH RADIAL FALLOFF: 1 at the center, 0 at the rectangle's edge, with the
  // curve squared so the light dies slowly. It was smoothstep(0.22,-0.03,d)
  // — a solid disc with 20% penumbra, which on the profiles screen came out like
  // a colored slab. The color comes from uCor (black = shadow; a profile's color
  // = ambient light in profile_picker.c). There was no caller in src/ before this.
  "  float t = clamp(-d * 2.0, 0.0, 1.0);\n"
  "  gl_FragColor = nv_dither(uCor.rgb, t * t * uFoco * uCor.a);\n"
  "}\n",

  // GFX_COLOR — retangulo/pilula de cor solida
  "void main(){\n"
  "  float m = borda(sdf(vUv, uRaio, uAspect));\n"
  "  if (m <= 0.001) discard;\n"
  "  gl_FragColor = vec4(uCor.rgb, uCor.a*m);\n"
  "}\n",

  // GFX_HERO — art of the top strip, dissolving into the background.
  //
  // The two ramps are the web app's, MEASURED on the pseudo-elements of
  // .home-modern-hero-media (getComputedStyle, not a reading of the stylesheet):
  //
  //   ::before  horizontal, covering the LEFT 639px of 1421 (= 45% of the UV):
  //             #0d0d0d -> 0.86 at 22% -> 0.56 at 46% -> 0.16 at 76% -> 0
  //   ::after   vertical, full height:
  //             0 up to 82% -> 0.25 at 89.2% -> 0.65 at 95.5% -> solid at the end
  //
  // They are PIECEWISE LINEAR ramps, so the math uses clamp and not smoothstep:
  // a single smoothstep does not pass through the intermediate points (at 89.2% it gave
  // 0.35 instead of 0.25) and it is precisely the middle of the ramp that you see.
  //
  // What was here before came from Apple's app: the vertical fade started at
  // 45% of the height, almost twice as early, and the horizontal one MULTIPLIED the color
  // (c*0.35) instead of merging into the background — which left the hard edge visible
  // instead of dissolving.
  "void main(){\n"
  "  vec3 c = texture2D(uTex, clamp(cover(vUv), 0.0, 1.0)).rgb;\n"
  "  vec3 bg = uFundo;\n"   // #0d0d0d fora do estilizado
  "  float y = vUv.y;\n"
  "  float av = clamp((y-0.820)/0.072,0.0,1.0)*0.25\n"
  "           + clamp((y-0.892)/0.063,0.0,1.0)*0.40\n"
  "           + clamp((y-0.955)/0.045,0.0,1.0)*0.35;\n"
  "  float t = vUv.x/0.45;\n"
  "  float ah = 1.0 - clamp(t/0.22,0.0,1.0)*0.14\n"
  "                 - clamp((t-0.22)/0.24,0.0,1.0)*0.30\n"
  "                 - clamp((t-0.46)/0.30,0.0,1.0)*0.40\n"
  "                 - clamp((t-0.76)/0.24,0.0,1.0)*0.16;\n"
  "  ah *= step(vUv.x, 0.45);\n"
  // uPar.x > 0.5 = RAMPS ONLY, as a veil with alpha: over the trailer that
  // plays behind the canvas in place of the art (trailer.h). Same rule as
  // GFX_DETAIL.
  "  if (uPar.x > 0.5) { gl_FragColor = nv_dither(bg, clamp(ah + av - ah*av, 0.0, 1.0) * uCor.a); return; }\n"
  "  if (uVaza > 0.5) { gl_FragColor = nv_dither(c, uCor.a * (1.0 - clamp(ah + av - ah*av, 0.0, 1.0))); return; }\n"
  "  c = mix(c, bg, clamp(ah + av - ah*av, 0.0, 1.0));\n"
  "  gl_FragColor = nv_dither(c, uCor.a);\n"
  "}\n",

  // GFX_VEIL — darkens the bottom AND the left, where the overlaid text sits
  "void main(){\n"
  "  float m = borda(sdf(vUv, uRaio, uAspect));\n"
  "  if (m <= 0.001) discard;\n"
  "  float gb = smoothstep(0.34, 1.0, vUv.y);\n"
  "  float ge = smoothstep(0.62, 0.0, vUv.x) * 0.78;\n"
  "  gl_FragColor = nv_dither(vec3(0.0), clamp(gb+ge-gb*ge,0.0,1.0)*uCor.a*m);\n"
  "}\n",

  // GFX_TEXT — the letter's shape comes from the texture's ALPHA, never from RGB
  "void main(){\n"
  "  vec4 g = texture2D(uTex, vUv);\n"
  "  gl_FragColor = vec4(g.rgb, g.a * uCor.a);\n"
  "}\n",

  // GFX_BG — art blurred by mipmap (uFoco carries the bias), with the
  // gradient measured on the device: light at the top, almost black at the bottom, vignette
  "void main(){\n"
  "  // A textura ja chega desfocada pelo gaussiano de duas passadas.\n"
  "  vec3 cb = texture2D(uTex, vec2(vUv.x, 1.0 - vUv.y)).rgb;\n"
  // Curve checked against a capture of Apple's app on the same TV: its
  // bottom is much darker than mine was (L~39 versus L~84 at 5/6 of the
  // height) and the side vignette is much deeper (L~55 at the edge versus L~139 in the
  // center, at the top). Without darkening the bottom the white text of the sections below
  // loses contrast; without the vignette the page has no center.
  // The drop starts late: in the original the background stays light until near
  // the middle and only then darkens. Chasing the reference's ABSOLUTE brightness would be a
  // mistake — it depends on the title's art, which is different — so what is copied
  // here is the shape of the curve.
  // It starts to fall earlier and from lower: with the peak at 1.12 the middle
  // band stayed too light and the gray text of the unfocused cards vanished inside
  // it. The background exists to give the page color, not to compete with the text.
  "  float ky = mix(0.92, 0.05, smoothstep(0.16, 0.98, vUv.y));\n"
  "  float vg = 1.0 - 0.66 * smoothstep(0.46, 0.0, min(vUv.x, 1.0 - vUv.x));\n"
  "  gl_FragColor = nv_dither(cb * ky * vg, uCor.a);\n"
  "}\n",

  // GFX_VEIL_TOP — top-to-bottom gradient, under the fixed header
  "void main(){\n"
  "  gl_FragColor = nv_dither(vec3(0.0), smoothstep(1.0,0.15,vUv.y)*uCor.a);\n"
  "}\n",

  // GFX_SNAP — ready-made image: no SDF, no effect, just the quad.
  // uPar.y > 0.5 says the source is an FBO: since the render target has its origin
  // at the BOTTOM corner and the rest of the app works with y growing downward, the
  // image comes out upside down if read directly.
  //
  // uv IN highp (Roro, 2026-12-08: "the screensaver is still shaky"). Declared
  // plain `vec2`, it took the file's default, mediump, and on the TV's Mali
  // that is fp16: 11 bits of mantissa, so a texture coordinate near 1.0 moves
  // in steps of 1/2048 — about one texel of a 1920 art. A picture that zooms
  // slowly (the screensaver) then had 90% of its pixels frozen from one frame
  // to the next and the rest jumping ~1 px, in a pattern that changes across
  // the screen: the image wobbled. The preview never showed it because
  // desktop GL ignores precision (simulation in tests/screensaver_precision.c).
  "void main(){\n"
  "  NV_HP vec2 uv = (uPar.y > 0.5) ? vec2(vUv.x, 1.0 - vUv.y) : vUv;\n"
  "  gl_FragColor = vec4(texture2D(uTex, uv).rgb, uCor.a);\n"
  "}\n",

  // GFX_PLAY — triangle pointing right. It exists as a primitive
  // because depending on the font's U+25B6 glyph is a lottery: if the embedded
  // family does not have the character, the symbol simply does not show up, and drawing a
  // rectangle in its place (which is what I had done) is worse than having nothing.
  "void main(){\n"
  "  float dy = abs(vUv.y - 0.5) * 2.0;\n"
  "  float m = smoothstep(0.02, -0.02, vUv.x - (1.0 - dy));\n"
  "  if (m <= 0.001) discard;\n"
  "  gl_FragColor = vec4(uCor.rgb, uCor.a * m);\n"
  "}\n",

  // GFX_BLUR — one pass of 9-sample Gaussian blur. uPar gives the
  // direction and the step (horizontal in one pass, vertical in the other). Splitting into
  // two passes costs 18 reads instead of the 81 of a 9x9 kernel.
  "void main(){\n"
  "  vec3 c = texture2D(uTex, vUv).rgb * 0.1633;\n"
  "  c += (texture2D(uTex, vUv + uPar).rgb        + texture2D(uTex, vUv - uPar).rgb)        * 0.1531;\n"
  "  c += (texture2D(uTex, vUv + uPar*2.0).rgb    + texture2D(uTex, vUv - uPar*2.0).rgb)    * 0.1224;\n"
  "  c += (texture2D(uTex, vUv + uPar*3.0).rgb    + texture2D(uTex, vUv - uPar*3.0).rgb)    * 0.0836;\n"
  "  c += (texture2D(uTex, vUv + uPar*4.0).rgb    + texture2D(uTex, vUv - uPar*4.0).rgb)    * 0.0477;\n"
  "  gl_FragColor = vec4(c, 1.0);\n"
  "}\n",

  // GFX_DETAIL — backdrop of the title screen, already with the vignette.
  //
  // MEASURED on the web app (getComputedStyle on .series-detail-vignette, not a reading
  // of the stylesheet): a linear-gradient(90deg) of #0d0d0d going to transparent, with
  // NINE stops — 0%:1.00  7.8%:0.95  17.16%:0.84  28.08%:0.70  40.56%:0.52
  // 51.48%:0.34  60.84%:0.18  70.2%:0.07  78%:0. After 78% the art shows
  // clean. As in the home hero, these are PIECEWISE LINEAR ramps: a single smoothstep
  // gets the middle wrong, which is precisely where the white text rests.
  //
  // The art goes in as "cover" with CENTER anchoring, which is what the web does in
  // practice: the rule is `background-position:100% 0`, but the backdrop is 16:9 in a
  // 16:9 frame and nothing is left over to shift.
  "void main(){\n"
  "  vec3 c = texture2D(uTex, clamp(cover(vUv), 0.0, 1.0)).rgb;\n"
  "  vec3 bg = uFundo;\n"   // #0d0d0d fora do estilizado
  "  float x = vUv.x;\n"
  "  float a = 1.0 - clamp(x/0.0780,0.0,1.0)*0.05\n"
  "                - clamp((x-0.0780)/0.0936,0.0,1.0)*0.11\n"
  "                - clamp((x-0.1716)/0.1092,0.0,1.0)*0.14\n"
  "                - clamp((x-0.2808)/0.1248,0.0,1.0)*0.18\n"
  "                - clamp((x-0.4056)/0.1092,0.0,1.0)*0.18\n"
  "                - clamp((x-0.5148)/0.0936,0.0,1.0)*0.16\n"
  "                - clamp((x-0.6084)/0.0936,0.0,1.0)*0.11\n"
  "                - clamp((x-0.7020)/0.0780,0.0,1.0)*0.07;\n"
  // uFoco = STRENGTH of the vignette: 1 at the top, 0 with the page scrolled. On the web the
  // vignette is a SIBLING LAYER of the backdrop and has its own opacity — on scroll,
  // `.detail-scrolled` takes the art to 0.15 AND the vignette to 0 (components.css:17348).
  // Here the two are merged into a single mode, for fill rate (see gfx.h:21-25),
  // so the vignette's opacity has to come in as a uniform. Without this it
  // stayed at FULL strength over art already at 15%, and the 78% on the left — which is
  // exactly where the text rests — turned solid black.
  // uPar.x > 0.5 = VIGNETTE ONLY, as a veil with alpha, no texture. It is what the
  // page draws over the trailer (trailer.h): the video is a plane BEHIND
  // the canvas, seen through a hole, and the title text needs the same
  // darkness on the left that it would have over the art. Same profile, same uFoco.
  "  if (uPar.x > 0.5) { gl_FragColor = nv_dither(bg, clamp(a,0.0,1.0) * uFoco * uCor.a); return; }\n"
  "  if (uVaza > 0.5) { gl_FragColor = nv_dither(c, uCor.a * (1.0 - clamp(a,0.0,1.0) * uFoco)); return; }\n"
  "  c = mix(c, bg, clamp(a,0.0,1.0) * uFoco);\n"
  "  gl_FragColor = nv_dither(c, uCor.a);\n"
  "}\n",

  // GFX_HERO_FULL — hero filling the entire screen.
  //
  // MEASURED on the pseudo-elements of .home-modern-hero-media with
  // `modernHeroFullScreenBackdropEnabled` on (1920x1062 at 0,0):
  //
  //   ::before  horizontal, covering the LEFT 1248px of 1920 (= 65%):
  //             #0d0d0d -> 0.90 at 22% -> 0.80 at 46% -> 0.42 at 76% -> 0
  //   ::after   vertical, full height:
  //             0 up to 64% -> 0.35 at 74.8% -> 0.75 at 85.6% -> solid at the end
  //
  // The percentage stops are the SAME as the strip hero's; what changes is the
  // coverage (65% of the width instead of 45%) and the depth. It makes sense: with
  // the art filling the whole screen, the text needs more dark background under it.
  // uSlide (gfx.h): the picture comes in over the one before, or gives way to the next.
  // Only the picture moves: the shade belongs to the page.
  // uOver = the ones sliding in over this one, {x, y, edge, strength}: what they cover is
  // not drawn, because their shade lets through what is under them (uVaza).
  "uniform vec3 uSlide;\n"
  "uniform vec4 uOver[2];\n"
  "float came(vec3 s){\n"
  "  vec2 e = vec2(s.x < 0.0 ? 1.0 + s.x - vUv.x : vUv.x - s.x, s.y < 0.0 ? 1.0 + s.y - vUv.y : vUv.y - s.y);\n"
  "  return smoothstep(0.0, s.z, abs(s.x) > abs(s.y) ? e.x : e.y);\n"
  "}\n"
  "void main(){\n"
  "  vec3 c = texture2D(uTex, clamp(cover(vUv - uSlide.xy), 0.0, 1.0)).rgb;\n"
  "  float in_ = 1.0;\n"
  "  if (uSlide.z > 0.0) in_ = came(uSlide);\n"
  "  if (uOver[0].w > 0.0) in_ *= 1.0 - uOver[0].w * came(uOver[0].xyz);\n"
  "  if (uOver[1].w > 0.0) in_ *= 1.0 - uOver[1].w * came(uOver[1].xyz);\n"
  "  vec3 bg = uFundo;\n"
  "  float y = vUv.y;\n"
  "  float av = clamp((y-0.640)/0.108,0.0,1.0)*0.35\n"
  "           + clamp((y-0.748)/0.108,0.0,1.0)*0.40\n"
  "           + clamp((y-0.856)/0.144,0.0,1.0)*0.25;\n"
  "  float t = vUv.x/0.65;\n"
  "  float ah = 1.0 - clamp(t/0.22,0.0,1.0)*0.10\n"
  "                 - clamp((t-0.22)/0.24,0.0,1.0)*0.10\n"
  "                 - clamp((t-0.46)/0.30,0.0,1.0)*0.38\n"
  "                 - clamp((t-0.76)/0.24,0.0,1.0)*0.42;\n"
  "  ah *= step(vUv.x, 0.65);\n"
  // uPar.y > 0.5 = THE 2.0 SHADE: the art fills the screen and ONE row of cards
  // sits on its lower third, so the dark climbs higher from the bottom, reaches a
  // bit further from the left, and a light one at the top holds the bar's text.
  "  if (uPar.y > 0.5) {\n"
  "    av = clamp((y-0.32)/0.64,0.0,1.0); av *= 1.35 - 0.35*av;\n"
  "    ah = 0.94 * clamp(1.0 - vUv.x/0.70,0.0,1.0);\n"
  "    ah = max(ah, 0.45 * clamp(1.0 - y/0.15,0.0,1.0));\n"
  // 2 and 3 = BESIDE A WALL OF POSTERS (title_stage.h). The picture is on one side and
  // dissolves into the page on the other, before the posters (2: at its right) or the
  // keyboard (3: at its left). The words stand on its lower half, the page's own at its top.
  "    if (uPar.y > 2.5) {\n"
  "      ah = max(1.0 - smoothstep(0.02, 0.42, vUv.x), 0.72 * clamp(1.0 - vUv.x/0.80,0.0,1.0));\n"
  "      ah = max(ah, 0.68 * clamp(1.0 - (y-0.12)/0.30,0.0,1.0));\n"
  "      av = clamp((y-0.26)/0.50,0.0,1.0); av *= 1.35 - 0.35*av;\n"
  "    } else if (uPar.y > 1.5) {\n"
  "      ah = max(smoothstep(0.46, 0.98, vUv.x), 0.50 * clamp(1.0 - vUv.x/0.85,0.0,1.0));\n"
  "      ah = max(ah, 0.84 * clamp(1.0 - (y-0.10)/0.34,0.0,1.0));\n"
  "      av = 0.94 * clamp((y-0.40)/0.50,0.0,1.0);\n"
  "    }\n"
  "    ah *= 1.0 - uFoco; av *= 1.0 - uFoco;\n"
  "  }\n"
  "  if (uPar.x > 0.5) { gl_FragColor = nv_dither(bg, clamp(ah + av - ah*av, 0.0, 1.0) * uCor.a); return; }\n"
  "  if (uVaza > 0.5) { gl_FragColor = nv_dither(c, uCor.a * in_ * (1.0 - clamp(ah + av - ah*av, 0.0, 1.0))); return; }\n"
  "  c = mix(c, bg, clamp(ah + av - ah*av, 0.0, 1.0));\n"
  "  gl_FragColor = nv_dither(c, uCor.a * in_);\n"
  "}\n",

  // GFX_RING — outline, solid or dashed, with no inside.
  //
  // It exists because the "unwatched episode" badge on the title page is a
  // RING, and with GFX_COLOR it came out as a gray disc. Painting the inside in the background color does not
  // solve it: there the veil is at 0.06 and the background shows through it, so the
  // "plug" would be visible as a lighter stain.
  //
  // The existing SDF gives the signed distance to the edge; a ring is
  // simply `abs(d) < espessura`. So this mode costs the same as
  // GFX_COLOR and serves a rounded rectangle just as well as a circle (radius
  // 0.5 on the shorter side = circle).
  //
  // Parameters, reusing uPar to avoid creating a new uniform:
  //   uPar.x = stroke thickness, on the same normalized scale as uRaio
  //            (fraction of the rect's HEIGHT: 2 px = 2.0/r.h — gfx_ring does the math)
  //   uPar.y = number of dotted-line strokes; 0 (or <0.5) = continuous ring
  //
  // THE STROKE STAYS INSIDE THE RECT, from d = -esp to d = 0, with a 1 px ramp
  // on both edges. It was `smoothstep(esp, esp*0.55, abs(d))`: a stroke CENTERED
  // on the edge, with the outer half falling outside the quad. On the straight sides that
  // half was clipped (leaving the inner side, with the outer edge hard) and
  // at the corners it showed. Measured: on the "Depois" pill (56 px, 1.5 px
  // stroke) one pixel line on the straight and two on the diagonal of the curve; on the
  // 3 px ring of Reproduzir, 2.3 px on the straight and 4.4 px at 45 degrees. It is the same
  // "squircle" that schedule_ui.c and saved_panel.c describe on a circle: straight
  // on all four sides (the quad's clip) and full on the diagonals. And the ramp was
  // 45% of the thickness: below ~2 px it was under 1 px and got jagged.
  // Now the thickness is the same along the whole outline and equal to the one asked for, and the outer edge
  // of the ring coincides with the rect's: ring and fill drawn on the same
  // rect give ONE edge only. A ring outside another piece: gfx_ring_outside.
  "void main(){\n"
  "  float d = sdf(vUv, uRaio, uAspect);\n"
  "  float esp = max(uPar.x, 0.0015);\n"
  "  float m = borda(d) * clamp(0.5 + (d + esp) * uAlt, 0.0, 1.0);\n"
  "  if (m <= 0.002) discard;\n"
  // A negative uPar.y clips the ring to show the progress of a long
  // press. It starts at the top and advances clockwise; positive remains
  // the number of strokes of the existing dotted ring.
  "  if (uPar.y < 0.0) {\n"
  "    vec2 p = (vUv - 0.5) * vec2(uAspect, 1.0);\n"
  "    float t = fract((atan(p.y, p.x) + 1.5707963) / 6.2831853);\n"
  "    float limite = -uPar.y;\n"
  "    m *= 1.0 - smoothstep(limite - 1.0/uAlt, limite + 1.0/uAlt, t);\n"
  "    if (m <= 0.002) discard;\n"
  "  }\n"
  "  if (uPar.y > 0.5) {\n"
  "    vec2 p = (vUv - 0.5) * vec2(uAspect, 1.0);\n"
  "    float t = fract((atan(p.y, p.x) / 6.2831853 + 0.5) * uPar.y);\n"
  // 50% cycle: half stroke, half gap, with the ends smoothed so the
  // dotted line does not shimmer when the circle is small.
  "    m *= smoothstep(0.56, 0.44, t);\n"
  "    if (m <= 0.002) discard;\n"
  "  }\n"
  "  gl_FragColor = vec4(uCor.rgb, uCor.a * m);\n"
  "}\n",

  // GFX_EYE — the "mark as watched" eye.
  //
  // The lens is the INTERSECTION of two large-radius discs offset up
  // and down; it is the classic construction of the almond shape, and comes out
  // cheaper (two distances) than trying two Bezier arcs. The outline is
  // `abs(d) < esp`, as in GFX_RING, and the iris is a filled disc in the center.
  //
  // uPar.x > 0.5 adds the diagonal slash ("unwatched" state): a
  // band around the line y = x, with the edge faded on both sides so the
  // stroke does not get jagged.
  "void main(){\n"
  "  vec2 p = (vUv - 0.5) * vec2(uAspect, 1.0);\n"
  // Centers at +-0.62 and radius 0.78: the resulting almond is about 1.0
  // wide by 0.32 tall, which is the proportion of the web glyph.
  "  float d = max(length(p - vec2(0.0, 0.62)) - 0.78,\n"
  "                length(p + vec2(0.0, 0.62)) - 0.78);\n"
  // Stroke of 0.055 and not 0.038: next to a 5px "+" the thin outline made
  // the eye look like it was from another icon family. The iris also grew.
  "  float esp = 0.055;\n"
  "  float m = smoothstep(esp, esp*0.45, abs(d));\n"
  "  m = max(m, smoothstep(0.185, 0.160, length(p)));\n"
  // The slash: erases a groove in the eye and draws the bar inside it, so that the
  // stroke reads on top of the lens as in the SVG (which uses two paths).
  // The slash crosses the whole eye, with a background groove so it
  // stands out over the lens — it is what the SVG does with two paths.
  "  if (uPar.x > 0.5) {\n"
  "    float r = (p.x - p.y) * 0.7071;\n"
  "    m *= smoothstep(0.045, 0.075, abs(r));\n"
  "    float lim = step(max(abs(p.x), abs(p.y) * 1.6), 0.60);\n"
  "    m = max(m, smoothstep(0.045, 0.026, abs(r)) * lim);\n"
  "  }\n"
  "  if (m <= 0.002) discard;\n"
  "  gl_FragColor = vec4(uCor.rgb, uCor.a * m);\n"
  "}\n",

  // GFX_SOURCES — three stacked bars, the bottom one shorter: it is the symbol of
  // "list of sources". It replaced the YouTube glyph on the third round button:
  // the app does not play YouTube trailers, and a button that promises what it does not do is
  // worse than a button with another function.
  "void main(){\n"
  "  vec2 p = (vUv - 0.5) * vec2(uAspect, 1.0);\n"
  // Three bars of 0.12 height, centered at -0.28, 0 and +0.28. The bottom one
  // has half the width, which is what makes the symbol read as a list and not as a
  // grid.
  "  float m = 0.0;\n"
  "  for (int i = 0; i < 3; i++) {\n"
  "    float cy = (float(i) - 1.0) * 0.28;\n"
  "    float larg = (i == 2) ? 0.24 : 0.46;\n"
  "    vec2 q = abs(p - vec2(0.0, cy)) - vec2(larg, 0.06) + 0.06;\n"
  "    float d = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - 0.06;\n"
  "    m = max(m, smoothstep(0.012, -0.012, d));\n"
  "  }\n"
  "  if (m <= 0.002) discard;\n"
  "  gl_FragColor = vec4(uCor.rgb, uCor.a * m);\n"
  "}\n",

  // GFX_BRAND — the shape comes from the ALPHA, the color from uCor. See the note in gfx.h.
  "void main(){\n"
  "  float m = texture2D(uTex, vUv).a;\n"
  "  gl_FragColor = vec4(uCor.rgb, uCor.a * m);\n"
  "}\n",

  // GFX_VEIL_LOW — pure vertical, transparent at the top. See the note in gfx.h.
  //
  // THE COLOR COMES FROM uCor.rgb and is no longer hardcoded black. Hardcoded black forces whoever
  // uses the veil to ERASE an art against the page background to leave
  // a seam: the veil converges to (0,0,0), the background is #0D0D0D, and where the art
  // ends there is a straight step from one edge of the screen to the other. It was what the capture
  // of the profile choice showed. The three previous callers already passed
  // 0,0,0, so for them nothing changes.
  "void main(){\n"
  "  float t = clamp(vUv.y, 0.0, 1.0);\n"
  "  float g = t * t * (3.0 - 2.0 * t);\n"
  "  g = g * g;\n"
  "  gl_FragColor = nv_dither(uCor.rgb, g * uCor.a);\n"
  "}\n",
  // GFX_SOCIAL: broad off-centre light, quiet left side for copy.
  "void main(){\n"
  "  vec2 p = vUv;\n"
  "  float glow = 1.0-smoothstep(0.0,0.95,length((p-vec2(0.88,0.18))*vec2(1.0,1.25)));\n"
  "  float ribbon = 1.0-smoothstep(0.04,0.40,abs(p.y-0.12-p.x*0.44));\n"
  "  vec3 c = mix(vec3(0.105,0.065,0.095),vec3(0.40,0.14,0.18),glow);\n"
  "  c += vec3(0.065,0.028,0.020)*ribbon*glow;\n"
  "  c = mix(c,vec3(0.047,0.045,0.055),smoothstep(0.44,1.0,p.y));\n"
  "  gl_FragColor = nv_dither(c,uCor.a);\n"
  "}\n",

  // GFX_AVATAR: exact radial mask. GFX_CARD uses the rounded-rectangle
  // SDF and parallax over-scan; on a small circle that left the
  // edge irregular and shifted the photograph inside the disc.
  "void main(){\n"
  "  vec2 p=(vUv-0.5)*vec2(uAspect,1.0);\n"
  "  float d=length(p);\n"
  // 1 px ramp INSIDE the disc (this mode's quad has no margin).
  // It was smoothstep(0.500,0.486): 1.4% of the height, 0.4 px on a disc of 27.
  "  float m=clamp((0.5-d)*uAlt,0.0,1.0);\n"
  "  if(m<=0.001) discard;\n"
  "  vec3 c=texture2D(uTex,clamp(cover(vUv),0.0,1.0)).rgb;\n"
  "  gl_FragColor=vec4(c,m*uCor.a);\n"
  "}\n",

  // GFX_PORTRAIT: preserves the vertical framing of the profile still and
  // anchors it to the right. Outside the photograph the shader is transparent, letting
  // the base hero show through without the seam of a second panel.
  "void main(){\n"
  // The pipeline may deliver JPEG/RGB or PNG with real alpha. We do not try to
  // guess the background by luminance: dark hair and clothes are also valid
  // pixels and a heuristic chroma key would erase them. Without a matte, the
  // fallback is the whole photo with a safe edge dissolve; with alpha, the
  // silhouette supplied by the source stays intact.
  // Editorial zoom: the reference does not show the whole portrait; it shows
  // the head filling the hero and exiting through the right edge. The vertical
  // crop enlarges the face without stretching the texture.
  "  float cropY=0.05;\n"
  "  float cropH=0.78;\n"
  "  float dispW=clamp((uTexAsp/uAspect)/cropH,0.46,0.90);\n"
  "  float x0=1.0-dispW;\n"
  "  float localX=clamp((vUv.x-x0)/dispW,0.0,1.0);\n"
  "  vec2 uv=vec2(localX,cropY+vUv.y*cropH);\n"
  "  float inside=step(x0,vUv.x)*step(vUv.x,1.0);\n"
  "  vec4 pix=texture2D(uTex,clamp(uv,0.0,1.0));\n"
  "  vec3 c=pix.rgb;\n"
  // Wide dissolve on all four edges: the portrait blends into the banner
  // instead of betraying a gray rectangle. The center stays intact so the
  // face keeps detail and contrast.
  "  float left=smoothstep(0.0,0.28,localX);\n"
  "  float right=1.0-smoothstep(0.82,1.0,localX);\n"
  "  float top=smoothstep(0.0,0.12,vUv.y);\n"
  "  float bottom=1.0-smoothstep(0.68,0.99,vUv.y);\n"
  "  float mask=inside*left*right*top*bottom*pix.a;\n"
  "  if(mask<=0.001) discard;\n"
  "  gl_FragColor=vec4(c,uCor.a*mask);\n"
  "}\n",

  // GFX_DISK: circular fill with antialiasing. Sitting behind the avatar it
  // produces a perfect ring without hiding image pixels or creating burrs.
  "void main(){\n"
  "  vec2 p=(vUv-0.5)*vec2(uAspect,1.0);\n"
  "  float m=clamp((0.5-length(p))*uAlt,0.0,1.0);\n"
  "  if(m<=0.001) discard;\n"
  "  gl_FragColor=vec4(uCor.rgb,uCor.a*m);\n"
  "}\n",

  // Production illustration: do not crop, recolor, flatten or add fake detail.
  // The caller fits the source aspect within the header, anchored right.
  "void main(){\n"
  "  vec4 c=texture2D(uTex,vUv);\n"
  "  float edge=smoothstep(0.0,0.32,vUv.x);\n"
  "  edge*=smoothstep(0.0,0.045,vUv.y);\n"
  "  edge*=1.0-smoothstep(0.84,1.0,vUv.y);\n"
  "  gl_FragColor=vec4(c.rgb,c.a*uCor.a*edge);\n"
  "}\n",

  // GFX_VEIL_CARD — the five-stop ramp of the episode card, per pixel.
  //
  // Written as three chained mix() calls instead of a loop: GLSL ES 1.00 does
  // not guarantee loops with a variable bound, and three mix calls compile to
  // the same handful of instructions the loop would generate.
  "void main(){\n"
  "  float m = borda(sdf(vUv, uRaio, uAspect));\n"
  "  if (m <= 0.001) discard;\n"
  "#ifdef GL_FRAGMENT_PRECISION_HIGH\n"
  "  highp float t = clamp(vUv.y, 0.0, 1.0);\n"
  "  highp float g = mix(0.06, 0.18, smoothstep(0.00, 0.22, t));\n"
  "  g = mix(g, 0.62, smoothstep(0.22, 0.52, t));\n"
  "  g = mix(g, 0.86, smoothstep(0.52, 0.82, t));\n"
  "  g = mix(g, 0.95, smoothstep(0.82, 1.00, t));\n"
  "#else\n"
  "  mediump float t = clamp(vUv.y, 0.0, 1.0);\n"
  "  float g = mix(0.06, 0.18, smoothstep(0.00, 0.22, t));\n"
  "  g = mix(g,   0.62, smoothstep(0.22, 0.52, t));\n"
  "  g = mix(g,   0.86, smoothstep(0.52, 0.82, t));\n"
  "  g = mix(g,   0.95, smoothstep(0.82, 1.00, t));\n"
  "#endif\n"
  // foco 1: the player's next episode, a large picture that stays clear above its name.
  "  if (uFoco > 0.5) g = 0.6 * smoothstep(0.30, 0.66, vUv.y) + 0.4 * smoothstep(0.62, 1.0, vUv.y);\n"
  "  gl_FragColor = nv_dither(uCor.rgb, uCor.a * g * m);\n"
  "}\n",

  // GFX_GLOW_TOP — light highlight at the top, per-pixel ramp, card corners.
  //
  // The ramp is the smoothstep SQUARED, for the same reason written in
  // GFX_VEIL_LOW: with a linear ramp the eye sees the second derivative and
  // a seam shows up where it starts — which is exactly the "streak" that a
  // flat rectangle already made, just weaker.
  "void main(){\n"
  "  float d = sdf(vUv, uRaio, uAspect);\n"
  "  float m = borda(d);\n"
  "  if (m <= 0.001) discard;\n"
  "  float t = 1.0 - smoothstep(0.0, max(uPar.x, 0.001), vUv.y);\n"
  "  gl_FragColor = nv_dither(uCor.rgb, uCor.a * t * t * m);\n"
  "}\n",

  // GFX_ART — the texture intact, clipped by the corners. See the note in gfx.h.
  "void main(){\n"
  "  float m = borda(sdf(vUv, uRaio, uAspect));\n"
  "  if (m <= 0.001) discard;\n"
  "  vec4 t = texture2D(uTex, vUv);\n"
  "  gl_FragColor = vec4(t.rgb, t.a * uCor.a * m);\n"
  "}\n",

  // GFX_LIGHT — the radial falloff of GFX_SHADOW, attached to the panel corners.
  // The distance is measured as a fraction of the HEIGHT on both axes (x is
  // multiplied by uAspect), otherwise the light comes out oval on a wide panel.
  "#ifdef GL_FRAGMENT_PRECISION_HIGH\n"
  "#define GFX_LUZ_PREC highp\n"
  "#else\n"
  "#define GFX_LUZ_PREC mediump\n"
  "#endif\n"
  "void main(){\n"
  "  float m = borda(sdf(vUv, uRaio, uAspect));\n"
  "  if (m <= 0.001) discard;\n"
  "  GFX_LUZ_PREC vec2 p = (vUv - uPar) * vec2(uAspect, 1.0);\n"
  // The squared linear falloff still showed a circular boundary on TVs with
  // low fragment precision. Using highp when the GPU offers it keeps mediump
  // from rounding the alpha bands; the cubic easing opens up the penumbra and
  // keeps the falloff the same shape on GLES2 TVs without highp.
  "  GFX_LUZ_PREC float t = clamp(1.0 - length(p) / max(uFoco, 0.001), 0.0, 1.0);\n"
  "  GFX_LUZ_PREC float suave = t * t * (3.0 - 2.0 * t);\n"
  "  gl_FragColor = nv_dither(uCor.rgb, suave * suave * uCor.a * m);\n"
  "}\n",

  // GFX_BELL — small bell outline resolved in the fragment shader. It is used
  // by the toast because a new texture might still be on the decode thread
  // when the notice enters; a native glyph has to be present on the first
  // frame and stays clean when the TV scales down.
  "void main(){\n"
  "  vec2 p = (vUv - 0.5) * vec2(uAspect, 1.0);\n"
  "  float dome = length((p - vec2(0.0, 0.035)) / vec2(0.275, 0.285)) - 1.0;\n"
  "  float shell = 1.0 - smoothstep(0.008, 0.045, abs(dome));\n"
  "  shell *= 1.0 - step(0.225, p.y);\n"
  "  vec2 qb = abs(p - vec2(0.0, 0.225)) - vec2(0.31, 0.035);\n"
  "  float bd = length(max(qb, 0.0)) + min(max(qb.x, qb.y), 0.0) - 0.035;\n"
  "  float base = 1.0 - smoothstep(0.008, 0.026, bd);\n"
  "  float top = 1.0 - smoothstep(0.010, 0.028, length((p - vec2(0.0, -0.285)) / vec2(0.045, 0.045)) - 1.0);\n"
  "  float clapper = 1.0 - smoothstep(0.010, 0.028, length((p - vec2(0.0, 0.300)) / vec2(0.055, 0.040)) - 1.0);\n"
  "  float m = max(max(shell, base), max(top, clapper));\n"
  "  if (m <= 0.002) discard;\n"
  "  gl_FragColor = vec4(uCor.rgb, uCor.a * m);\n"
  "}\n",

  // GFX_SKELETON — the LOADING card: the #2C2C2C surface with a light band
  // that crosses the SCREEN (not each card on its own). uPar.x = where the wave
  // is, as a fraction of the screen width; uPar.y = x of the card, same
  // fraction; uFoco = width of the card, likewise. This way the cards in a row
  // light up in sequence, like a single light passing by, and the math is the
  // same as GFX_COLOR plus one exp — no extra drawing.
  "void main(){\n"
  "  float m = borda(sdf(vUv, uRaio, uAspect));\n"
  "  if (m <= 0.001) discard;\n"
  "  float x = uPar.y + vUv.x * uFoco + (1.0 - vUv.y) * 0.05 - uPar.x;\n"
  "  float b = exp(-x*x*70.0);\n"
  "  gl_FragColor = vec4(uCor.rgb + b * 0.05, uCor.a * m);\n"
  "}\n",

  // GFX_LINE — distance to the segment; smooth core and quadratic halo. All in
  // units of the rectangle's height, which is the only scale the shader has.
  "void main(){\n"
  "  vec2 p = vUv * vec2(uAspect, 1.0);\n"
  "  float g = uRaio;\n"
  "  vec2 a = vec2(g, uPar.x > 0.5 ? 1.0 - g : g);\n"
  "  vec2 b = vec2(uAspect - g, uPar.x > 0.5 ? g : 1.0 - g);\n"
  "  vec2 ab = b - a;\n"
  "  float t = clamp(dot(p - a, ab) / max(dot(ab, ab), 0.000001), 0.0, 1.0);\n"
  "  float d = length(p - a - ab * t);\n"
  "  float nucleo = 1.0 - smoothstep(uFoco * 0.5, uFoco * 1.6, d);\n"
  "  float h = clamp(1.0 - d / max(g, 0.0001), 0.0, 1.0);\n"
  "  float m = max(nucleo, h * h * 0.32);\n"
  "  if (m <= 0.003) discard;\n"
  "  gl_FragColor = vec4(uCor.rgb, uCor.a * m);\n"
  "}\n",

  // GFX_SKY — cell hash without sine (the sine of a large number in mediump
  // turns into stripes on Mali); highp only where it exists.
  "\n#ifdef GL_ES\n#ifdef GL_FRAGMENT_PRECISION_HIGH\nprecision highp float;\n#endif\n#endif\n"
  "float h12(vec2 c){\n"
  "  vec3 p3 = fract(vec3(c.xyx) * 0.1031);\n"
  "  p3 += dot(p3, p3.yzx + 33.33);\n"
  "  return fract((p3.x + p3.y) * p3.z);\n"
  "}\n"
  "void main(){\n"
  "  vec2 q = vUv * vec2(uAspect, 1.0);\n"
  "  vec2 gr = q * 58.0 + uPar;\n"
  "  vec2 c = floor(gr);\n"
  "  vec2 f = fract(gr) - 0.5;\n"
  "  float h = h12(c);\n"
  "  float h2 = fract(h * 17.13);\n"
  "  vec2 o = (vec2(h2, fract(h * 31.7)) - 0.5) * 0.55;\n"
  "  float d = length(f - o);\n"
  "  float tw = 0.62 + 0.38 * sin(uFoco * (0.6 + 1.8 * h2) + h * 40.0);\n"
  "  float s = step(0.972, h) * (1.0 - smoothstep(0.02, 0.07 + 0.10 * h2 * h2, d)) * tw * (0.35 + 0.65 * h2);\n"
  "  float s2 = step(0.996, h) * (1.0 - smoothstep(0.0, 0.40, d)) * 0.20;\n"
  // The reading column (right) gets half the stars.
  "  s *= 1.0 - 0.55 * smoothstep(0.68, 0.72, vUv.x);\n"
  "  float n1 = 1.0 - smoothstep(0.0, 0.95, length((q - vec2(uAspect * 0.36, 0.50)) * vec2(0.62, 1.0)));\n"
  "  float n2 = 1.0 - smoothstep(0.0, 0.70, length((q - vec2(uAspect * 0.80, 0.18)) * vec2(0.80, 1.0)));\n"
  "  vec3 base = vec3(0.018, 0.019, 0.030) + uCor.rgb * (0.20 * n1 * n1) + vec3(0.20, 0.24, 0.42) * (0.07 * n2 * n2);\n"
  "  gl_FragColor = nv_dither(base + vec3(0.82, 0.86, 1.0) * (s + s2), 1.0);\n"
  "}\n",

  // GFX_COLOR_GRAD — GFX_COLOR with the three gradient stops in place of the color.
  // The direction is almost horizontal (78/22): on a wide button the whole
  // gradient fits in what the eye sees, and the shadow sits in the bottom-right
  // corner, where the light of a surface lit from the top-left would fall. The
  // slow shift (uTempo) is the light wandering across the material, ~9 s per
  // lap; the 6% highlight at the top is what makes the surface read as a
  // material and not as paint.
  "vec3 grad3(float t){\n"
  "  t = clamp(t, 0.0, 1.0);\n"
  "  return t < 0.5 ? mix(uGrad0, uGrad1, t * 2.0) : mix(uGrad1, uGrad2, t * 2.0 - 1.0);\n"
  "}\n"
  "void main(){\n"
  "  float m = borda(sdf(vUv, uRaio, uAspect));\n"
  "  if (m <= 0.001) discard;\n"
  "  float t = vUv.x * 0.78 + vUv.y * 0.22 + 0.10 * sin(uTempo * 0.7);\n"
  "  vec3 c = grad3(t) + (1.0 - vUv.y) * 0.06;\n"
  "  gl_FragColor = nv_dither(c, uCor.a * m);\n"
  "}\n",

  // GFX_RING_GRAD — the GFX_RING ring with the gradient ROTATING around it:
  // the light stop travels along the outline (one lap every ~7 s). It is the
  // "living" focus ring; static with reduced animations.
  "vec3 grad3(float t){\n"
  "  t = clamp(t, 0.0, 1.0);\n"
  "  return t < 0.5 ? mix(uGrad0, uGrad1, t * 2.0) : mix(uGrad1, uGrad2, t * 2.0 - 1.0);\n"
  "}\n"
  "void main(){\n"
  "  float d = sdf(vUv, uRaio, uAspect);\n"
  "  float esp = max(uPar.x, 0.0015);\n"
  "  float m = borda(d) * clamp(0.5 + (d + esp) * uAlt, 0.0, 1.0);\n"
  "  if (m <= 0.002) discard;\n"
  "  vec2 p = (vUv - 0.5) * vec2(uAspect, 1.0);\n"
  "  if (uPar.y > 0.5) {\n"
  "    float tt = fract((atan(p.y, p.x) / 6.2831853 + 0.5) * uPar.y);\n"
  "    m *= smoothstep(0.56, 0.44, tt);\n"
  "    if (m <= 0.002) discard;\n"
  "  }\n"
  "  float g = 0.5 + 0.5 * cos(atan(p.y, p.x) - uTempo * 0.9);\n"
  "  gl_FragColor = vec4(grad3(g), uCor.a * m);\n"
  "}\n",

  // GFX_AMBIENT — four region lights, large and soft, breathing.
  //
  // The centers sit OUTSIDE the screen (the light enters from the edges, like
  // that of a wall behind the TV) and oscillate a few percent at different
  // periods, and so does each one's intensity: no two ever peak together, so
  // the screen does not "pulse", it breathes. The color is the WEIGHTED
  // average of the lights and the alpha is their sum, at most 0.5 — the light
  // tints, it does not paint.
  //
  // DITHER: the nv_dither from the header. The one here added n/255 to the
  // color AND the alpha without dividing by the alpha, and with alpha at most
  // 0.5 the final pixel moved a quarter of a step — too little to undo the
  // banding the C9 showed. highp where it exists: the sum of the four lights
  // is wide and slow.
  "\n#ifdef GL_ES\n#ifdef GL_FRAGMENT_PRECISION_HIGH\nprecision highp float;\n#endif\n#endif\n"
  "float luz(vec2 q, vec2 c, float r){\n"
  "  float k = 1.0 - smoothstep(0.0, r, length(q - c));\n"
  "  return k * k;\n"
  "}\n"
  "void main(){\n"
  "  float A = uAspect;\n"
  "  vec2 q = vUv * vec2(A, 1.0);\n"
  "  float b = uTempo * 0.35;\n"
  "  float wE = luz(q, vec2(-0.12*A + 0.03*sin(b),         0.55 + 0.06*sin(b*0.7)), 1.05) * (0.85 + 0.15*sin(b*0.9));\n"
  "  float wD = luz(q, vec2( 1.12*A + 0.03*sin(b+2.0),     0.45 + 0.06*cos(b*0.8)), 1.05) * (0.85 + 0.15*sin(b*1.1+1.7));\n"
  "  float wT = luz(q, vec2( 0.55*A + 0.08*sin(b*0.5+1.0), -0.28), 0.95) * (0.85 + 0.15*sin(b*0.7+3.1));\n"
  "  float wB = luz(q, vec2( 0.45*A + 0.08*cos(b*0.6),     1.28), 0.95) * (0.85 + 0.15*sin(b*1.3+4.4));\n"
  "  float w = wE + wD + wT + wB;\n"
  "  vec3 c = (uReg0*wE + uReg1*wD + uReg2*wT + uReg3*wB) / max(w, 0.001);\n"
  "  gl_FragColor = nv_dither(c, min(w, 1.0) * 0.5 * uCor.a);\n"
  "}\n",

  // GFX_GLASS_TOP: uPar gives the origin in the captured strip; foco/varre, its
  // size. The art behind takes part in the glass color every frame.
  "void main(){\n"
  "  float m = borda(sdf(vUv, uRaio, uAspect));\n"
  "  if (m <= 0.001) discard;\n"
  "  vec2 uv = uPar + vUv * vec2(uFoco, uVarre);\n"
  "  uv.y = 1.0 - uv.y;\n"
  "  vec3 c = texture2D(uTex, clamp(uv, 0.0, 1.0)).rgb;\n"
  "  c = mix(c, vec3(0.065, 0.069, 0.078), 0.58);\n"
  "  c += (1.0 - smoothstep(0.0, 0.85, vUv.y)) * 0.035;\n"
  "  gl_FragColor = nv_dither(c, uCor.a * m);\n"
  "}\n",

  // GFX_ECLIPSE: one eye. The quad is ECL_EXT radii to each side, q is in radii.
  // uFoco = open, uRaio = lid, uPar = where it looks. The colors and proportions
  // are the opening's (tools/brand/looks.js, palette eclipse). highp: a slow
  // glance in fp16 would move in steps.
  "\n#ifdef GL_ES\n#ifdef GL_FRAGMENT_PRECISION_HIGH\nprecision highp float;\n#endif\n#endif\n"
  "float seg(float x, float a, float b){ return clamp((x - a) / (b - a), 0.0, 1.0); }\n"
  "vec4 over(vec4 t, vec4 b){ float a = t.a + b.a * (1.0 - t.a); return vec4((t.rgb * t.a + b.rgb * b.a * (1.0 - t.a)) / max(a, 0.004), a); }\n"
  "void main(){\n"
  "  vec2 q = (vUv - 0.5) * " ECL_EXT_GL ";\n"
  "  float px = " ECL_EXT_GL " / uAlt, lid = uRaio;\n"
  "  float up = min(seg(uFoco, 0.02, 0.20), 1.0 - seg(lid, 0.80, 0.92));\n"
  "  vec4 o = vec4(0.0);\n"
  "  if (up > 0.0) {\n"
  "    float e = max(uFoco, 0.02), k = min(e, 1.0);\n"
  "    vec2 p = vec2(q.x / (1.0 + (1.0 - k) * 0.12), q.y / e);\n"
  "    float h = clamp((length(p - vec2(0.0, lid * 0.34)) - 0.9 + lid * 0.3) / (0.85 + lid * 0.3), 0.0, 1.0);\n"
  "    o = h < 0.25 ? mix(vec4(1.0, 0.690, 0.471, 0.50), vec4(0.878, 0.439, 0.361, 0.20), h / 0.25)\n"
  "                 : mix(vec4(0.878, 0.439, 0.361, 0.20), vec4(0.478, 0.169, 0.290, 0.0), (h - 0.25) / 0.75);\n"
  "    o.a *= 1.0 - lid * 0.72;\n"
  "    float t = clamp((p.x * 1.2 + p.y * 2.0 + 2.72) / 5.44, 0.0, 1.0);\n"
  "    vec3 c = t < 0.40 ? mix(vec3(1.0, 0.965, 0.886), vec3(1.0, 0.788, 0.561), t / 0.40)\n"
  "           : t < 0.72 ? mix(vec3(1.0, 0.788, 0.561), vec3(0.878, 0.439, 0.361), (t - 0.40) / 0.32)\n"
  "                      : mix(vec3(0.878, 0.439, 0.361), vec3(0.478, 0.169, 0.290), (t - 0.72) / 0.28);\n"
  "    vec2 d = p - uPar * 0.1372;\n"
  "    c *= 1.0 - clamp(0.5 - (length(d) - 0.86) * k / px, 0.0, 1.0);\n"
  "    vec2 s = d - vec2(0.19 + uPar.x * 0.12, -0.21 + uPar.y * 0.12); s.y = abs(s.y);\n"
  "    float tri = max(-s.x, s.x * 0.5 + s.y * 0.8660254) - 0.0985;\n"
  "    c = mix(c, vec3(1.0, 0.914, 0.80), clamp(0.5 - tri * k / px, 0.0, 1.0));\n"
  // The lid: a dark curve coming down, with the light on its edge.
  "    if (lid > 0.005) {\n"
  "      float x = (p.x + 1.2) / 2.4, y = p.y - (2.0 * lid - 1.0 + 0.6 * x * (1.0 - x));\n"
  "      c = mix(c, vec3(0.110, 0.071, 0.063), clamp(0.5 - y * k / px, 0.0, 1.0));\n"
  "      c = mix(c, vec3(1.0, 0.745, 0.549), 0.75 * clamp(0.5 - (abs(y) - max(0.0175, 0.6 * px)) * k / px, 0.0, 1.0));\n"
  "    }\n"
  "    o = over(vec4(c, clamp(0.5 - (length(p) - 1.0) * k / px, 0.0, 1.0)), o);\n"
  "    o.a *= up;\n"
  "  }\n"
  // Asleep: one line of light, an arc with round ends.
  "  if (up < 1.0) {\n"
  "    vec2 d = vec2(abs(q.x), q.y + 0.62);\n"
  "    float l = d.x <= d.y ? abs(length(d) - 1.06) : length(d - vec2(0.7495));\n"
  "    o = over(vec4(1.0, 0.851, 0.659, (1.0 - up) * clamp(0.5 - (l - max(0.05, 0.7 * px)) / px, 0.0, 1.0)), o);\n"
  "  }\n"
  "  if (o.a <= 0.002) discard;\n"
  "  gl_FragColor = nv_dither(o.rgb, o.a * uCor.a);\n"
  "}\n",

  // GFX_ECLIPSE_BEAD: the last bright bead of the sun at the edge of the moon.
  // uPar = unit vector to the bead, uFoco = open.
  "\n#ifdef GL_ES\n#ifdef GL_FRAGMENT_PRECISION_HIGH\nprecision highp float;\n#endif\n#endif\n"
  "vec4 over(vec4 t, vec4 b){ float a = t.a + b.a * (1.0 - t.a); return vec4((t.rgb * t.a + b.rgb * b.a * (1.0 - t.a)) / max(a, 0.004), a); }\n"
  "void main(){\n"
  "  vec2 p = (vUv - 0.5) * " ECL_BEAD_GL ";\n"
  "  float px = " ECL_BEAD_GL " / uAlt, k = clamp(uFoco, 0.02, 1.0); p.y /= k;\n"
  "  float l = length(p), b = length(p - uPar), w = acos(clamp(dot(p, uPar) / max(l, 0.001), -1.0, 1.0)) / 3.14159265;\n"
  "  float h = clamp((l - 0.96) / 0.54, 0.0, 1.0);\n"
  "  vec4 o = vec4(1.0, 0.690, 0.471, 0.18 * (1.0 - h) * (1.0 - h));\n"
  "  float g = clamp(1.0 - b / 0.95, 0.0, 1.0);\n"
  "  o = over(vec4(mix(vec3(0.6, 0.25, 0.32), vec3(1.0, 0.72, 0.48), g), 0.72 * g * g * g), o);\n"
  "  o = over(vec4(0.0, 0.0, 0.0, clamp(0.5 - (l - 1.0) * k / px, 0.0, 1.0)), o);\n"
  "  vec3 c = w < 0.16 ? mix(vec3(1.0, 0.965, 0.886), vec3(1.0, 0.698, 0.478), w / 0.16)\n"
  "         : w < 0.50 ? mix(vec3(1.0, 0.698, 0.478), vec3(0.541, 0.275, 0.282), (w - 0.16) / 0.34)\n"
  "                    : mix(vec3(0.541, 0.275, 0.282), vec3(0.290, 0.141, 0.188), (w - 0.50) / 0.50);\n"
  "  o = over(vec4(c, clamp(0.5 - (abs(l - 1.0) - 0.011) * k / px, 0.0, 1.0)), o);\n"
  "  float s = clamp(1.0 - b / 0.17, 0.0, 1.0);\n"
  "  o = over(vec4(mix(vec3(1.0, 0.72, 0.48), vec3(1.0, 0.98, 0.94), smoothstep(0.35, 0.75, s)), smoothstep(0.0, 0.72, s)), o);\n"
  "  if (o.a <= 0.002) discard;\n"
  "  gl_FragColor = nv_dither(o.rgb, o.a * uCor.a * clamp(uFoco * 5.0, 0.0, 1.0));\n"
  "}\n",

  // GFX_ECLIPSE_EDGE: the light behind a card. The quad is the card plus uFoco (a
  // fraction of the quad's height, ECL_EDGE px) on every side; uPar = the light's
  // offset and uRaio = the card's corner, in the same unit.
  "\n#ifdef GL_ES\n#ifdef GL_FRAGMENT_PRECISION_HIGH\nprecision highp float;\n#endif\n#endif\n"
  "float rr(vec2 p, vec2 b, float r){ vec2 q = abs(p) - b + r; return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r; }\n"
  "void main(){\n"
  "  vec2 p = (vUv - 0.5) * vec2(uAspect, 1.0), b = vec2(uAspect, 1.0) * 0.5 - uFoco;\n"
  "  float u = uFoco / " ECL_EDGE_GL ", m = clamp(0.5 + rr(p, b, uRaio) * uAlt, 0.0, 1.0);\n"
  "  if (m <= 0.002) discard;\n"
  "  float d = rr(p - uPar, b + 2.5 * u, uRaio + 2.5 * u), n = max(length(uPar), 0.00001);\n"
  "  vec2 v = uPar / n;\n"
  "  float s = clamp(0.5 + 0.5 * dot(p, v) / dot(abs(v), b), 0.0, 1.0);\n"
  "  float line = clamp(0.5 - d * uAlt, 0.0, 1.0), g = clamp(1.0 - max(d, 0.0) / (30.0 * u), 0.0, 1.0);\n"
  "  g *= g * (0.10 + 0.46 * s) * clamp((uFoco - rr(p, b, uRaio)) / (8.0 * u), 0.0, 1.0);\n"
  "  vec3 c = mix(uCor.rgb, vec3(1.0, 0.965, 0.886), 0.92 * smoothstep(0.50, 1.0, s) * line);\n"
  "  gl_FragColor = nv_dither(c, uCor.a * m * max(line, g));\n"
  "}\n",

  // GFX_FILM_VEIL: the shade under the player's controls, in the scene's own shadow.
  // Piecewise ramps measured on the design page, from the bottom of the screen up.
  "uniform vec3 uDeep;\n"
  "float seg(float x, float a, float b){ return clamp((x - a) / (b - a), 0.0, 1.0); }\n"
  "void main(){\n"
  "  float a;\n"
  "  if (uPar.y > 0.5) a = 0.94 - 0.28 * smoothstep(0.20, 0.62, vUv.x) + 0.12 * smoothstep(0.62, 1.0, vUv.x);\n"
  "  else {\n"
  "    float t = (1.0 - vUv.y) * uFoco;\n"
  "    float c = 1.0 - 0.12 * seg(t, 0.0, 0.22) - 0.30 * seg(t, 0.22, 0.38) - 0.58 * smoothstep(0.36, 0.64, t);\n"
  "    float r = 1.0 - 0.03 * seg(t, 0.0, 0.44) - 0.19 * seg(t, 0.44, 0.56) - 0.78 * smoothstep(0.54, 0.86, t);\n"
  "    a = mix(c, r, uPar.x);\n"
  "  }\n"
  "  gl_FragColor = nv_dither(uDeep, clamp(a, 0.0, 1.0) * uCor.a);\n"
  "}\n",

  // GFX_FILM_BAR: the texture's three rows are the top, the middle and the bottom of
  // the bar. What has not been played yet is dimmer.
  "void main(){\n"
  "  float m = borda(sdf(vUv, uRaio, uAspect));\n"
  "  if (m <= 0.001) discard;\n"
  "  vec3 c = texture2D(uTex, vec2(clamp(vUv.x, 0.0, 1.0), (clamp(vUv.y, 0.0, 1.0) * 2.0 + 0.5) / 3.0)).rgb;\n"
  "  NV_HP float s = clamp((vUv.x - uFoco) * uAspect * uAlt + 0.5, 0.0, 1.0);\n"
  "  c = mix(c, mix(vec3(dot(c, vec3(0.30, 0.59, 0.11))), c, 0.8) * 0.5, s);\n"
  "  gl_FragColor = vec4(c, m * uCor.a);\n"
  "}\n",

  // GFX_FILM_EYE: a black disc in front of the scene's light. q is in radii.
  "\n#ifdef GL_ES\n#ifdef GL_FRAGMENT_PRECISION_HIGH\nprecision highp float;\n#endif\n#endif\n"
  "uniform vec3 uLit;\nuniform vec3 uAcc;\nuniform vec3 uDeep;\n"
  "vec4 over(vec4 t, vec4 b){ float a = t.a + b.a * (1.0 - t.a); return vec4((t.rgb * t.a + b.rgb * b.a * (1.0 - t.a)) / max(a, 0.004), a); }\n"
  "void main(){\n"
  "  vec2 q = (vUv - 0.5) * 2.0 * " FILM_EYE_GL ";\n"
  "  float px = 2.0 * " FILM_EYE_GL " / uAlt, l = length(q);\n"
  "  float g1 = clamp(1.0 - (l - 1.0) / 2.1, 0.0, 1.0), g2 = clamp(1.0 - (l - 1.0) / 0.6, 0.0, 1.0);\n"
  "  vec4 o = over(vec4(uLit, 0.42 * g2 * g2), vec4(uAcc, 0.46 * g1 * g1 * g1));\n"
  "  float t = clamp((q.x * 0.5 + q.y * 0.866 + 1.366) / 2.732, 0.0, 1.0);\n"
  "  vec3 c = t < 0.26 ? mix(vec3(1.0), uLit, clamp((t - 0.04) / 0.22, 0.0, 1.0))\n"
  "         : t < 0.62 ? mix(uLit, uAcc, (t - 0.26) / 0.36) : mix(uAcc, uDeep, (t - 0.62) / 0.38);\n"
  "  float in_ = clamp(0.5 - (length(q - vec2(uPar.x * 0.10, 0.0)) - 0.87) / px, 0.0, 1.0);\n"
  "  c = mix(c, mix(vec3(1.0), vec3(0.0), uFoco), in_);\n"
  "  o = over(vec4(c, clamp(0.5 - (l - 1.0) / px, 0.0, 1.0)), o);\n"
  "  if (o.a <= 0.002) discard;\n"
  "  gl_FragColor = nv_dither(o.rgb, o.a * uCor.a);\n"
  "}\n",

  // GFX_FILM_RING: an eclipse. The bright part of the ring is what has been watched.
  "\n#ifdef GL_ES\n#ifdef GL_FRAGMENT_PRECISION_HIGH\nprecision highp float;\n#endif\n#endif\n"
  "uniform vec3 uLit;\nuniform vec3 uAcc;\n"
  "vec4 over(vec4 t, vec4 b){ float a = t.a + b.a * (1.0 - t.a); return vec4((t.rgb * t.a + b.rgb * b.a * (1.0 - t.a)) / max(a, 0.004), a); }\n"
  "void main(){\n"
  "  vec2 q = (vUv - 0.5) * 2.0 * " FILM_RING_GL ";\n"
  "  float px = 2.0 * " FILM_RING_GL " / uAlt, l = length(q);\n"
  "  float h = clamp((l - 0.95) / 0.65, 0.0, 1.0);\n"
  "  vec4 o = vec4(uAcc, (h < 0.3 ? mix(0.55, 0.20, h / 0.3) : 0.20 * (1.0 - (h - 0.3) / 0.7)));\n"
  "  o = over(vec4(0.0, 0.0, 0.0, clamp(0.5 - (l - 1.0) / px, 0.0, 1.0)), o);\n"
  "  o = over(vec4(uAcc * 0.55, 0.60 * clamp(0.5 - (abs(l - 1.0) - 0.017) / px, 0.0, 1.0)), o);\n"
  // Distance to the arc: along it, the ring; past its two ends, the ends.
  "  float w = atan(q.x, -q.y); if (w < 0.0) w += 6.2831853;\n"
  "  float e = uFoco * 6.2831853; vec2 tip = vec2(sin(e), -cos(e));\n"
  "  float d = w <= e ? abs(l - 1.0) : min(length(q - vec2(0.0, -1.0)), length(q - tip));\n"
  "  float g = clamp(1.0 - d / 0.20, 0.0, 1.0);\n"
  "  o = over(vec4(mix(uAcc, uLit, 0.5), 0.55 * g * g), o);\n"
  "  o = over(vec4(mix(uLit, vec3(1.0), 0.25), clamp(0.5 - (d - 0.034) / px, 0.0, 1.0)), o);\n"
  "  float s = clamp(1.0 - length(q - tip) / 0.26, 0.0, 1.0);\n"
  "  o = over(vec4(mix(uLit, vec3(1.0), smoothstep(0.55, 0.85, s)), smoothstep(0.0, 0.85, s)), o);\n"
  "  if (o.a <= 0.002) discard;\n"
  "  gl_FragColor = nv_dither(o.rgb, o.a * uCor.a);\n"
  "}\n",

  // GFX_PICTURE. See the note in gfx.h.
  "void main(){\n"
  "  float m = borda(sdf(vUv, uRaio, uAspect));\n"
  "  if (m <= 0.001) discard;\n"
  "  vec2 uv = cover(vUv);\n"
  "  float over = uTexAsp > 0.0 ? max(0.0, 1.0 - uTexAsp / uAspect) : 0.0;\n"
  "  uv.y -= over * 0.22;\n"
  "  vec3 c = texture2D(uTex, clamp(uv, 0.0, 1.0)).rgb;\n"
  "  float k = smoothstep(0.26, 0.96, vUv.y);\n"
  "  c = mix(c, uCor.rgb, uFoco * 0.94 * (1.0 - (1.0 - k) * (1.0 - k)));\n"
  "  if (uPar.x > 0.0) m *= 1.0 - smoothstep(0.05, uPar.x, vUv.x);\n"
  "  gl_FragColor = nv_dither(c, uCor.a * m);\n"
  "}\n",
};

// Each body declares what it uses; assembling only what is needed keeps the shader lean.
static const struct { int sdf, cover; } NEEDS[GFX_NMODES] = {
  {1,1}, {1,0}, {1,0}, {0,1}, {1,0}, {0,0}, {0,0}, {0,0}, {0,0}, {0,0}, {0,0},
  {0,1}, {0,1},
  {1,0},   /* GFX_RING */
  {0,0},   /* GFX_EYE    — own SDF, not the rectangle's */
  {0,0},   /* GFX_SOURCES  — idem */
  {0,0},   /* GFX_BRAND   — only the texture alpha: no SDF, no cover */
  {0,0},   /* GFX_VEIL_LOW — degrade vertical puro */
  {0,0},   /* GFX_SOCIAL */
  {0,1},   /* GFX_AVATAR */
  {0,0},   /* GFX_PORTRAIT */
  {0,0},   /* GFX_DISK */
  {0,0},   /* GFX_EDITORIAL */
  {1,0},   /* GFX_VEIL_CARD — needs the SDF: the veil follows the card corners */
  {1,0},   /* GFX_GLOW_TOP — same, and for the same reason */
  {1,0},   /* GFX_ART — SDF for the corners; without cover, the art is not cropped */
  {1,0},   /* GFX_LIGHT — SDF for the panel corners */
  {0,0},   /* GFX_BELL — vector glyph, no texture and no rectangle SDF */
  {1,0}    /* GFX_SKELETON — SDF for the card corners */,
  {0,0},   /* GFX_LINE — distance to the segment, no rectangle SDF */
  {0,0},   /* GFX_SKY — procedural, no texture */
  {1,0},   /* GFX_COLOR_GRAD — SDF do GFX_COLOR */
  {1,0},   /* GFX_RING_GRAD — SDF do GFX_RING */
  {0,0},   /* GFX_AMBIENT — procedural, full screen */
  {1,0},   /* GFX_GLASS_TOP — mascara arredondada */
  {0,0},   /* GFX_ECLIPSE — its own circles */
  {0,0},   /* GFX_ECLIPSE_BEAD — idem */
  {0,0},   /* GFX_ECLIPSE_EDGE — two rounded rectangles of its own */
  {0,0},   /* GFX_FILM_VEIL — ramps */
  {1,0},   /* GFX_FILM_BAR — SDF for its round ends */
  {0,0},   /* GFX_FILM_EYE — its own circles */
  {0,0},   /* GFX_FILM_RING — idem */
  {1,1}    /* GFX_PICTURE — SDF for the corners, cover for the crop */
};

static GLuint compiles(GLenum kind, const char *src) {
  GLuint s = glCreateShader(kind);
  glShaderSource(s, 1, &src, NULL);
  glCompileShader(s);
  GLint ok = 0; glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
  if (!ok) { char log[700]; glGetShaderInfoLog(s, 700, NULL, log); printf("gfx shader: %s\n", log); }
  return s;
}

int gfx_start(void) {
  GLuint vs = compiles(GL_VERTEX_SHADER, VS);
  char source2[9000];
  for (int m = 0; m < GFX_NMODES; m++) {
    snprintf(source2, sizeof source2, "%s%s%s%s", FS_HEAD,
             NEEDS[m].sdf ? FS_SDF : "", NEEDS[m].cover ? FS_COVER : "",
             FS_BODY[m]);
    GLuint p = glCreateProgram();
    glAttachShader(p, vs);
    glAttachShader(p, compiles(GL_FRAGMENT_SHADER, source2));
    glBindAttribLocation(p, 0, "aPos");
    glLinkProgram(p);
    GLint ok = 0; glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) { char log[700]; glGetProgramInfoLog(p, 700, NULL, log);
               printf("gfx link mode %d: %s\n", m, log); return 0; }
    progs[m].prog = p;
    progs[m].rect = glGetUniformLocation(p, "uRect");
    progs[m].screen = glGetUniformLocation(p, "uTela");
    progs[m].tex  = glGetUniformLocation(p, "uTex");
    progs[m].focus = glGetUniformLocation(p, "uFoco");
    progs[m].pair  = glGetUniformLocation(p, "uPar");
    progs[m].radius = glGetUniformLocation(p, "uRaio");
    progs[m].color  = glGetUniformLocation(p, "uCor");
    progs[m].asp  = glGetUniformLocation(p, "uAspect");
    progs[m].texAsp = glGetUniformLocation(p, "uTexAsp");
    progs[m].forceCover = glGetUniformLocation(p, "uForceCover");
    progs[m].border  = glGetUniformLocation(p, "uBorda");
    progs[m].sweep  = glGetUniformLocation(p, "uVarre");
    progs[m].drift  = glGetUniformLocation(p, "uDrift");
    progs[m].slide  = glGetUniformLocation(p, "uSlide");
    progs[m].over   = glGetUniformLocation(p, "uOver");
    progs[m].bg  = glGetUniformLocation(p, "uFundo");
    progs[m].grad0  = glGetUniformLocation(p, "uGrad0");
    progs[m].grad1  = glGetUniformLocation(p, "uGrad1");
    progs[m].grad2  = glGetUniformLocation(p, "uGrad2");
    progs[m].time_  = glGetUniformLocation(p, "uTempo");
    progs[m].reg0   = glGetUniformLocation(p, "uReg0");
    progs[m].reg1   = glGetUniformLocation(p, "uReg1");
    progs[m].reg2   = glGetUniformLocation(p, "uReg2");
    progs[m].reg3   = glGetUniformLocation(p, "uReg3");
    progs[m].leaks   = glGetUniformLocation(p, "uVaza");
    progs[m].lit    = glGetUniformLocation(p, "uLit");
    progs[m].acc    = glGetUniformLocation(p, "uAcc");
    progs[m].deep   = glGetUniformLocation(p, "uDeep");
    progs[m].alt    = glGetUniformLocation(p, "uAlt");
    progs[m].margin = glGetUniformLocation(p, "uMargem");
    progs[m].altCurrent = -1.0f;
    progs[m].marginCurrent = 0.0f;   // the default of a freshly linked uniform is 0
    glUseProgram(p);
    glUniform2f(progs[m].screen, NV_SCREEN_W, NV_SCREEN_H);
    glUniform1i(progs[m].tex, 0);
  }
  glUseProgram(progs[GFX_CARD].prog);
  progCurrent = GFX_CARD;

  // The quad goes in a BUFFER, not a pointer to process memory.
  //
  // GLES2 and desktop GL accept a client-side array in glVertexAttribPointer,
  // and that is why this worked on the LG TV and on the Mac throughout the
  // project. WebGL does NOT: the Tizen target runs inside Chromium, which
  // rejects every draw with "INVALID_OPERATION: drawArrays: no buffer is bound
  // to enabled attribute" — as a WARNING, stopping nothing. The app came up,
  // measured a frame, wrote telemetry, and the screen was BLACK. It was the
  // port's first defect.
  //
  // The buffer is single and stays bound forever: every draw in the app is
  // this same 4-vertex quad, deformed by the uRect uniform in the vertex
  // shader. No other place in the code binds GL_ARRAY_BUFFER, so there is
  // nothing to restore per frame.
  {
    static const GLfloat quad[] = { 0,0, 1,0, 0,1, 1,1 };
    GLuint vbo = 0;
    glGenBuffers(1, &vbo);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof quad, quad, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, (const void *)0);
  }
  glEnable(GL_BLEND);
  // SEPARATE blend for color and alpha, and the alpha's GL_ONE is no detail.
  //
  // With GL_SRC_ALPHA on both channels, each translucent draw computes
  // dst.a = a*a + dst.a*(1-a) — that is, it PUNCHES A HOLE in its own surface.
  // A 40% veil drops the destination alpha from 1.0 to 0.76. On the TV the
  // compositor mixes the window with whatever is behind it using that alpha,
  // so the hole shows up as a dark smudge; in a glReadPixels capture it is
  // invisible, because the capture reads the color and not the composition.
  // This applies to ALL the app's veils and fades, not just the video screen.
  glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
  return 1;
}

static void desfEnd(void);
static void glassTopEnd(void);
void gfx_end(void) {
  desfEnd();
  glassTopEnd();
  for (int m = 0; m < GFX_NMODES; m++)
    if (progs[m].prog) { glDeleteProgram(progs[m].prog); progs[m].prog = 0; }
  progCurrent = -1;
}

// Last texture seen at bind. The driver even ignores a rebind of the same
// name, but only after paying for the call entry — and in a frame full of
// text the SAME glyph texture is drawn several times in a row.
static GLuint texCurrent = 0;

// Call when a texture is destroyed (the name may be reused by
// glGenTextures) or when someone called glBindTexture outside gfx_rect
// (art upload, glyph raster) — in both cases the cache would lie.
// tex = 0 means "forget everything": it is what the uploads use.
static void desfForgetSource(GLuint tex);
void gfx_tex_forget(GLuint tex) {
  if (tex == 0 || texCurrent == tex) texCurrent = 0;
  // Art texture about to be destroyed: its blurred copy stops being valid,
  // because the name may come back from glGenTextures with ANOTHER image.
  if (tex) desfForgetSource(tex);
}
void gfx_program_lost(void) { progCurrent = -1; texCurrent = 0; }

int    gfx_n_rect = 0, gfx_n_prog = 0, gfx_n_bind = 0, gfx_n_others = 0;
double gfx_ms_rect = 0.0, gfx_ms_others = 0.0;
// FILL SUBMITTED in the frame, in full screens (1920x1080 = 1.0).
// On this Mali the cost is per fragment, not per call: the note at the top of
// this file says TWO full-screen layers dropped the frame to ~40fps.
// Without counting the area, "how many full layers does this screen have" is
// a guess — with the counter it is a per-frame measurement.
double gfx_fill = 0.0;
int    gfx_n_full = 0;   // draws covering >= 50% of the screen
static double gfxFreqMs = 0.0;
static int desfGeneratedFrame = 0;   // ver gfx_blurred
void gfx_new_frame(void) {
  gfx_n_rect = gfx_n_prog = gfx_n_bind = gfx_n_others = 0;
  gfx_ms_rect = gfx_ms_others = 0.0;
  gfx_fill = 0.0; gfx_n_full = 0;
  desfGeneratedFrame = 0;
}
// Clock for the GL points that are NOT gfx_rect: scissor, snapshot FBO and the
// three blur passes. On a tile-based GPU switching render target in the
// middle of the frame forces a tile flush — and it is the natural suspect for
// the CPU cost left inside app_draw after discounting gfx_rect and text.
#define GFX_OTHER_INI() \
  if (gfxFreqMs == 0.0) gfxFreqMs = 1000.0 / (double)SDL_GetPerformanceFrequency(); \
  Uint64 tO_ = SDL_GetPerformanceCounter()
#define GFX_OTHER_END() do { \
  gfx_ms_others += (double)(SDL_GetPerformanceCounter() - tO_) * gfxFreqMs; \
  gfx_n_others++; } while (0)

void gfx_rect(GfxRect r, GLuint tex, GfxMode mode, float focus,
              float parx, float pary, float radius,
              float cr, float cg, float cb, float ca) {
  if ((int)mode < 0 || (int)mode >= GFX_NMODES) return;
  // THE HIGHLIGHT COLOR IS THE SIGNATURE. With the gradient on, every rectangle
  // or ring painted EXACTLY with the live highlight (the three floats that
  // settings_accent returned, with no math in between) is a highlight surface,
  // and becomes a gradient here. Whoever darkens or mixes the highlight
  // (ar*0.8) does not match and stays flat, which is right: that is already
  // another color. Three comparisons per rectangle, and only with the
  // gradient on.
  if (nv_grad_active && (mode == GFX_COLOR || mode == GFX_RING) &&
      cr == nv_accent_live[0] && cg == nv_accent_live[1] && cb == nv_accent_live[2])
    mode = mode == GFX_COLOR ? GFX_COLOR_GRAD : GFX_RING_GRAD;
  if (gfxFreqMs == 0.0) gfxFreqMs = 1000.0 / (double)SDL_GetPerformanceFrequency();
  (void)gfxFreqMs;
#ifdef NV_PERF_THIN
  Uint64 t0 = SDL_GetPerformanceCounter();
#endif
  gfx_n_rect++;
  { float area = (r.w * r.h) / (NV_SCREEN_W * NV_SCREEN_H);
    gfx_fill += area;
    if (area >= 0.5f) gfx_n_full++; }
  Program *P = &progs[mode];
  if (progCurrent != (int)mode) { glUseProgram(P->prog); progCurrent = (int)mode; gfx_n_prog++; }
  // A uniform that the mode's shader does not declare comes back as -1 from the
  // link; passing -1 to glUniform is a valid no-op but still pays the GL call
  // traversal. In a typical home frame there are hundreds of gfx_rect, most in
  // modes that do not use focus/parallax/texAsp, so the cheap test here spares
  // the expensive call.
  glUniform4f(P->rect, r.x, r.y, r.w, r.h);
  if (P->focus >= 0)   glUniform1f(P->focus, focus);
  if (P->pair >= 0)    glUniform2f(P->pair, parx, pary);
  if (P->radius >= 0)   glUniform1f(P->radius, radius);
  if (P->asp >= 0)    glUniform1f(P->asp, r.h > 0 ? r.w / r.h : 1.0f);
  if (P->texAsp >= 0) glUniform1f(P->texAsp, gfx_tex_aspect_current);
  if (P->forceCover >= 0) glUniform1f(P->forceCover, gfx_card_force_cover_current);
  if (P->border >= 0)  glUniform1f(P->border, gfx_border_focus_current);
  if (P->sweep >= 0)  glUniform1f(P->sweep, gfx_sweep_current);
  if (P->drift >= 0)  glUniform3fv(P->drift, 1, gfx_drift_current);
  if (P->slide >= 0)  glUniform3fv(P->slide, 1, gfx_slide_current);
  if (P->over >= 0)   glUniform4fv(P->over, 2, gfx_over_current[0]);
  // Only the three ramp modes declare uFundo: it is one call per highlight or
  // detail background drawn, not per rectangle.
  if (P->bg >= 0)  glUniform3f(P->bg, NV_COLOR_BG_R, NV_COLOR_BG_G, NV_COLOR_BG_B);
  // Live color: only the modes that declare it (gradient, light, ramps) pay for the call.
  if (P->grad0 >= 0) {
    glUniform3fv(P->grad0, 1, nv_grad_live[0]);
    glUniform3fv(P->grad1, 1, nv_grad_live[1]);
    glUniform3fv(P->grad2, 1, nv_grad_live[2]);
  }
  if (P->time_ >= 0)  glUniform1f(P->time_, nv_time_live);
  if (P->reg0 >= 0) {
    glUniform3fv(P->reg0, 1, nv_ambient_live[0]);
    glUniform3fv(P->reg1, 1, nv_ambient_live[1]);
    glUniform3fv(P->reg2, 1, nv_ambient_live[2]);
    glUniform3fv(P->reg3, 1, nv_ambient_live[3]);
  }
  if (P->lit >= 0)    glUniform3fv(P->lit, 1, gfx_light_current[0]);
  if (P->acc >= 0)    glUniform3fv(P->acc, 1, gfx_light_current[1]);
  if (P->deep >= 0)   glUniform3fv(P->deep, 1, gfx_light_current[2]);
  if (P->leaks >= 0)   glUniform1f(P->leaks, nv_ambient_force > 0.001f ? 1.0f : 0.0f);
  // Height in pixels of the TARGET (the layout is 1920x1080; on retina or in a
  // snapshot the target has another size): the SDF edge ramp measures 1 px of it.
  //
  // SHARP-CORNER RECTANGLE (radius 0) STAYS AS IT WAS: edge on the pixel, no
  // margin or ramp (huge uAlt = step). A 1 px line, clock hand and divider
  // fall on fractional positions; with the ramp they become two half-strength
  // lines — blurry. Only the curve needs antialiasing.
  // The two values are cached per program: a row of identical cards does not
  // repeat the call.
  { float alt = r.h * (float)screenH / NV_SCREEN_H, mg = 0.0f;
    if (NEEDS[mode].sdf) {
      if (radius > 0.0f) mg = 1.0f; else alt = 8192.0f;
    }
    if (P->alt >= 0 && alt != P->altCurrent) { glUniform1f(P->alt, alt); P->altCurrent = alt; }
    if (P->margin >= 0 && mg != P->marginCurrent) { glUniform1f(P->margin, mg); P->marginCurrent = mg; } }
  if (P->color >= 0)    glUniform4f(P->color, cr, cg, cb, ca * gfx_opacity_group);
  if (tex && tex != texCurrent) {
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, tex);
    texCurrent = tex;
    gfx_n_bind++;
  }
  glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
#ifdef NV_PERF_THIN
  gfx_ms_rect += (double)(SDL_GetPerformanceCounter() - t0) * gfxFreqMs;
#endif
}

void gfx_color(GfxRect r, float radius, float cr, float cg, float cb, float ca) {
  gfx_rect(r, 0, GFX_COLOR, 0, 0, 0, radius, cr, cg, cb, ca);
}
// THE "IMMERSIVE DYNAMICS" LIGHT IS BAKED INTO A SMALL FRAME. MEASURED on the
// owner's C9 on 26/09/2026: with the theme on, the idle home dropped to 34 fps,
// worst frame 50 ms — GFX_AMBIENT ran four smoothsteps, a hash and highp on
// EACH of the 2 million pixels, every frame, twice when the detail was on top.
// The light is huge and soft: 320x180 holds everything it has, and the
// bilinear of the upscale is the blur itself. The small frame is redrawn only
// when something changes — colors, strength, the tinted background — or every
// 1/12 s for the breathing, which is slow (periods of tens of seconds). The
// per-frame cost becomes one quad with ONE texture read.
//
// The bake already includes the BACKGROUND underneath (clear to the
// NV_COR_FUNDO color) and comes out OPAQUE: in both callers the light enters
// right above a flat background of that same color (the clear in main.c; the
// detail's gfx_color with the same alpha), so painting background+light with the
// caller's alpha gives the same result.
#define AMB_W 320
#define AMB_H 180
static GLuint ambFbo, ambTex;
static int ambFailed;
static float ambKey[20];

static int ambPrepare(void) {
  GLenum st;
  if (ambFbo) return 1;
  if (ambFailed) return 0;
  glGenTextures(1, &ambTex);
  glBindTexture(GL_TEXTURE_2D, ambTex);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, AMB_W, AMB_H, 0, GL_RGB, GL_UNSIGNED_BYTE, NULL);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  gfx_tex_forget(0);  // the bind above was outside gfx_rect
  glGenFramebuffers(1, &ambFbo);
  glBindFramebuffer(GL_FRAMEBUFFER, ambFbo);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, ambTex, 0);
  st = glCheckFramebufferStatus(GL_FRAMEBUFFER);
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  if (st != GL_FRAMEBUFFER_COMPLETE) {
    printf("[color] immersive light without a small frame (fbo 0x%x): drawing directly\n", st);
    glDeleteFramebuffers(1, &ambFbo); glDeleteTextures(1, &ambTex);
    ambFbo = ambTex = 0; ambFailed = 1;
    return 0;
  }
  memset(ambKey, 0, sizeof ambKey);
  ambKey[0] = -1.0f;
  return 1;
}

static void ambBake(void) {
  float k[20];
  int i, j, n = 0;
  GLint fboAnt, vpAnt[4];
  int twAnt = screenW, thAnt = screenH;
  GfxRect screen = { 0, 0, NV_SCREEN_W, NV_SCREEN_H };
  k[n++] = floorf(nv_time_live * 12.0f);
  k[n++] = nv_ambient_force;
  k[n++] = NV_COLOR_BG_R; k[n++] = NV_COLOR_BG_G; k[n++] = NV_COLOR_BG_B;
  for (i = 0; i < 4; i++) for (j = 0; j < 3; j++) k[n++] = nv_ambient_live[i][j];
  if (!memcmp(k, ambKey, sizeof(float) * (size_t)n)) return;
  memcpy(ambKey, k, sizeof(float) * (size_t)n);
  {
    GFX_OTHER_INI();
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &fboAnt);
    glGetIntegerv(GL_VIEWPORT, vpAnt);
    glBindFramebuffer(GL_FRAMEBUFFER, ambFbo);
    screenW = AMB_W; screenH = AMB_H;
    glViewport(0, 0, AMB_W, AMB_H);
    glClearColor(NV_COLOR_BG_R, NV_COLOR_BG_G, NV_COLOR_BG_B, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    gfx_rect(screen, 0, GFX_AMBIENT, 0, 0, 0, 0, 1, 1, 1, nv_ambient_force);
    screenW = twAnt; screenH = thAnt;
    glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)fboAnt);
    glViewport(vpAnt[0], vpAnt[1], vpAnt[2], vpAnt[3]);
    GFX_OTHER_END();
  }
}

void gfx_ambient_prepare(void) {
  if (nv_ambient_force <= 0.003f || snapActive || !ambPrepare()) return;
  ambBake();
}

void gfx_ambient(float alpha) {
  float a = nv_ambient_force * alpha;
  GfxRect screen = { 0, 0, NV_SCREEN_W, NV_SCREEN_H };
  if (a <= 0.003f) return;
  // Inside a snapshot (another FBO active) or without FBO: the old path.
  if (snapActive || !ambPrepare() || ambKey[0] < 0.0f) {
    gfx_rect(screen, 0, GFX_AMBIENT, 0, 0, 0, 0, 1, 1, 1, a);
    return;
  }
  // The bake lives in gfx_ambient_prepare, BEFORE the screen clear: switching
  // target with the screen already cleared forces the tile-based GPU to write
  // and re-read the screen.
  // (Measured on the C9: that was not what cost — it was the blending, below —
  // but the right place to switch target is still before the clear.)
  gfx_tex_aspect_current = 0.0f;
  // OPAQUE WITHOUT BLENDING when the caller is the clear in main.c (alpha 1):
  // the bake already carries the background underneath, so it REPLACES the
  // clear and the GPU does not need to read the screen to blend. MEASURED on
  // the C9: the same quad with blending cost enough to drop the idle home
  // from 60 to 48 fps.
  if (alpha >= 0.999f && gfx_opacity_group >= 0.999f) {
    glDisable(GL_BLEND);
    gfx_rect(screen, ambTex, GFX_SNAP, 0, 0.0f, 1.0f, 0.0f, 0, 0, 0, 1.0f);
    glEnable(GL_BLEND);
  } else {
    gfx_rect(screen, ambTex, GFX_SNAP, 0, 0.0f, 1.0f, 0.0f, 0, 0, 0, alpha);
  }
}
void gfx_ring(GfxRect r, float radius, float esp,
              float cr, float cg, float cb, float ca) {
  if (r.h <= 0.0f || esp <= 0.0f) return;
  gfx_rect(r, 0, GFX_RING, 0, esp / r.h, 0, radius, cr, cg, cb, ca);
}
void gfx_ring_progress(GfxRect r, float esp, float progress,
                        float cr, float cg, float cb, float ca) {
  if (r.h <= 0.0f || esp <= 0.0f || progress <= 0.0f) return;
  if (progress >= 1.0f) {
    gfx_ring(r, 0.5f, esp, cr, cg, cb, ca);
    return;
  }
  gfx_rect(r, 0, GFX_RING, 0, esp / r.h, -progress,
           0.5f, cr, cg, cb, ca);
}
// CONCENTRIC: the rect grows by g = gap + thickness on each side and the
// radius in pixels grows by the SAME g. With the normalized radius copied from
// the piece (the common mistake), the ring's corner ends up tighter than the
// piece's and the gap between the two fattens along the diagonal — or thins,
// when the piece is rounder than the ring.
void gfx_ring_outside(GfxRect piece, float radius, float slack, float esp,
                   float cr, float cg, float cb, float ca) {
  float g = slack + esp;
  GfxRect r = { piece.x - g, piece.y - g, piece.w + 2.0f * g, piece.h + 2.0f * g };
  if (piece.h <= 0.0f) return;
  gfx_ring(r, (radius * piece.h + g) / r.h, esp, cr, cg, cb, ca);
}
void gfx_eclipse_eye(float cx, float cy, float r, float lookX, float lookY, float open, float lid, float a) {
  float s = r * ECL_EXT;
  if (a <= 0.003f || r <= 0.0f) return;
  gfx_rect((GfxRect){ cx - s * 0.5f, cy - s * 0.5f, s, s }, 0, GFX_ECLIPSE, open, lookX, lookY,
           lid < 0.0f ? 0.0f : lid > 1.0f ? 1.0f : lid, 1, 1, 1, a);
}
void gfx_eclipse_bead(float cx, float cy, float r, float dirX, float dirY, float open, float a) {
  float s = r * ECL_BEAD;
  if (a <= 0.003f || r <= 0.0f) return;
  gfx_rect((GfxRect){ cx - s * 0.5f, cy - s * 0.5f, s, s }, 0, GFX_ECLIPSE_BEAD, open, dirX, dirY, 0, 1, 1, 1, a);
}
void gfx_film_eye(float cx, float cy, float r, float look, float eye, float a) {
  float s = r * FILM_EYE;
  if (a <= 0.003f || r <= 0.0f) return;
  gfx_rect((GfxRect){ cx - s, cy - s, s * 2.0f, s * 2.0f }, 0, GFX_FILM_EYE, eye, look, 0, 0, 1, 1, 1, a);
}
void gfx_film_ring(float cx, float cy, float r, float progress, float a) {
  float s = r * FILM_RING;
  if (a <= 0.003f || r <= 0.0f) return;
  gfx_rect((GfxRect){ cx - s, cy - s, s * 2.0f, s * 2.0f }, 0, GFX_FILM_RING, progress, 0, 0, 0, 1, 1, 1, a);
}
void gfx_eclipse_edge(GfxRect card, float radius, float lx, float ly, float cr, float cg, float cb, float a) {
  GfxRect q = { card.x - ECL_EDGE, card.y - ECL_EDGE, card.w + 2.0f * ECL_EDGE, card.h + 2.0f * ECL_EDGE };
  if (a <= 0.003f || card.w <= 0.0f || card.h <= 0.0f) return;
  gfx_rect(q, 0, GFX_ECLIPSE_EDGE, ECL_EDGE / q.h, lx / q.h, ly / q.h, radius * card.h / q.h, cr, cg, cb, a);
}
void gfx_card_focus_glass(GfxRect r, float radius, float focus, float alpha,
                           float cr, float cg, float cb) {
  float f, luminance, wash, baseR, baseG, baseB;
  GfxRect halo;
  if (r.w <= 0.0f || r.h <= 0.0f || alpha <= 0.001f) return;
  f = focus < 0.0f ? 0.0f : (focus > 1.0f ? 1.0f : focus);
  luminance = cr * 0.2126f + cg * 0.7152f + cb * 0.0722f;
  wash = 0.29f * (1.0f - 0.48f * (luminance > 0.65f ? (luminance - 0.65f) / 0.35f : 0.0f));
  baseR = 0.057f + cr * 0.028f;
  baseG = 0.062f + cg * 0.028f;
  baseB = 0.078f + cb * 0.032f;
  if (f > 0.001f) {
    float slack = 0.38f;
    halo.x = r.x - r.h * slack;
    halo.y = r.y - r.h * slack;
    halo.w = r.w + r.h * slack * 2.0f;
    halo.h = r.h * (1.0f + slack * 2.0f);
    gfx_rect(halo, 0, GFX_SHADOW, 1.0f, 0, 0, 0.5f,
             cr, cg, cb, 0.44f * f * alpha);
  }
  // The background lets the panel behind it show through; two light passes
  // create the color wash and the wide glass reflection without outline or
  // steps.
  gfx_color(r, radius, baseR, baseG, baseB, alpha * (0.93f - 0.08f * f));
  if (f > 0.001f) {
    gfx_rect(r, 0, GFX_VEIL_CARD, 0, 0, 0, radius,
             cr, cg, cb, wash * f * alpha);
    gfx_rect(r, 0, GFX_GLOW_TOP, 0, 0.38f, 0, radius,
             0.88f, 0.92f, 1.0f, 0.13f * f * alpha);
  }
}
void gfx_light_corner(GfxRect r, float radius, float cx, float cy, float reach,
                   float cr, float cg, float cb, float ca) {
  if (r.w <= 0.0f || r.h <= 0.0f || ca <= 0.001f) return;
  gfx_rect(r, 0, GFX_LIGHT, reach / r.h, cx / r.w, cy / r.h, radius, cr, cg, cb, ca);
}
// Transparent hole through which the device's video plane shows.
//
// It must be with blend OFF. With blend on, writing alpha 0 merely mixes with
// what is already in the destination and the final alpha stays 1 — the
// surface remains opaque and the video stays invisible, with no error at all.
// And the alpha here is the window's compositing channel, so this only has
// effect with SDL_GL_ALPHA_SIZE 8 requested before creating the window.
void gfx_hole(GfxRect r) {
  gfx_hole_radius(r, 0.0f);
}

void gfx_hole_radius(GfxRect r, float radius) {
  glDisable(GL_BLEND);
  gfx_rect(r, 0, GFX_COLOR, 0, 0, 0, radius, 0, 0, 0, 0);
  glEnable(GL_BLEND);
}

// The same hole, only `k` (0..1) open: the screen's own drawing is left at 1 - k
// over the video. The framebuffer is premultiplied (see the blend in gfx_start),
// so colour and alpha go down together. Lets a page fade in over the video.
void gfx_hole_fade(GfxRect r, float radius, float k) {
  if (k <= 0.002f) return;
  if (k >= 0.998f) { gfx_hole_radius(r, radius); return; }
  glBlendFunc(GL_ZERO, GL_ONE_MINUS_SRC_ALPHA);
  gfx_rect(r, 0, GFX_COLOR, 0, 0, 0, radius, 0, 0, 0, k);
  glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
}

// MULTIPLY what is already drawn in `r` by `k` (0..1), colour only: with
// GL_ZERO/GL_SRC_COLOR the destination becomes dst * (k,k,k,1), so the alpha
// the TV composites with (the video hole, the veils) is untouched and only the
// graphics get darker. Used to dim the player's controls on HDR video.
void gfx_multiply(GfxRect r, float k) {
  if (k >= 0.999f) return;
  if (k < 0.0f) k = 0.0f;
  glBlendFunc(GL_ZERO, GL_SRC_COLOR);
  gfx_rect(r, 0, GFX_COLOR, 0, 0, 0, 0.0f, k, k, k, 1.0f);
  glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
}

void gfx_skeleton(GfxRect r, float radius, float cr, float cg, float cb, float ca) {
  // With reduced animations, the static surface: it is the same "loading" with
  // nothing passing over it.
  if (anim_policy_reduced) { gfx_color(r, radius, cr, cg, cb, ca); return; }
  // 1.8 s cycle: 1.35 s crossing (from -0.25 to 1.35 of the screen) and the rest
  // with the wave offscreen, so the screen breathes between one pass and the
  // next.
  Uint32 ms = SDL_GetTicks() % 1800u;
  float wave = -0.25f + 1.60f * ((float)ms / 1350.0f);
  gfx_rect(r, 0, GFX_SKELETON, r.w / NV_SCREEN_W, wave, r.x / NV_SCREEN_W, radius,
           cr, cg, cb, ca);
}

void gfx_texture(GfxRect r, GLuint tex) {
  gfx_rect(r, tex, GFX_CARD, 0, 0, 0, 0.0f, 0, 0, 0, 1);
}

int gfx_snap_start(int w, int h) {
  snapW = w; snapH = h;
  glGenTextures(1, &snapTex);
  glBindTexture(GL_TEXTURE_2D, snapTex);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, w, h, 0, GL_RGB, GL_UNSIGNED_BYTE, NULL);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  gfx_tex_forget(0);  // the bind above was outside gfx_rect
  glGenFramebuffers(1, &snapFbo);
  glBindFramebuffer(GL_FRAMEBUFFER, snapFbo);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, snapTex, 0);
  GLenum st = glCheckFramebufferStatus(GL_FRAMEBUFFER);
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  if (st != GL_FRAMEBUFFER_COMPLETE) {
    printf("snapshot unavailable (fbo 0x%x) — going on without it\n", st);
    glDeleteFramebuffers(1, &snapFbo); glDeleteTextures(1, &snapTex);
    snapFbo = snapTex = 0;
    return 0;
  }
  return 1;
}

// A second one, only made the first time a photograph is taken while another is
// still fading: the new one is drawn WITH the old one on top, so it shows exactly
// what was on the screen. Reading and writing the same texture is not allowed.
static GLuint snapTex2, snapFbo2;
static int snapSwaps;
int gfx_snap_begin_over(void) {
  if (!snapFbo || snapActive) return 0;
  if (!snapFbo2) {
    GLuint t = snapTex, f = snapFbo;
    int ok = gfx_snap_start(snapW, snapH);
    snapTex2 = snapTex; snapFbo2 = snapFbo;
    snapTex = t; snapFbo = f;
    if (!ok) { snapTex2 = snapFbo2 = 0; return 0; }
  }
  { GLuint f = snapFbo; snapFbo = snapFbo2; gfx_snap_begin(); snapFbo = f; }
  snapSwaps = 1;
  return 1;
}

int gfx_snap_ok(void) { return snapFbo != 0; }
unsigned int gfx_snap_texture(void) { return snapTex; }

void gfx_snap_begin(void) {
  if (!snapFbo || snapActive) return;
  GFX_OTHER_INI();
  snapScreenW = screenW; snapScreenH = screenH;
  screenW = snapW; screenH = snapH;
  snapActive = 1;
  glGetIntegerv(GL_FRAMEBUFFER_BINDING, &snapFboAnt);
  glGetIntegerv(GL_VIEWPORT, snapVpAnt);
  glBindFramebuffer(GL_FRAMEBUFFER, snapFbo);
  // uTela stays in full-screen coordinates: the smaller viewport does the
  // downscale by itself, and no layout code needs to know an FBO exists.
  glViewport(0, 0, snapW, snapH);
  GFX_OTHER_END();
}

void gfx_snap_finish(void) {
  if (!snapFbo || !snapActive) return;
  GFX_OTHER_INI();
  screenW = snapScreenW; screenH = snapScreenH;
  snapActive = 0;
  if (snapSwaps) {
    GLuint t = snapTex, f = snapFbo;
    snapTex = snapTex2; snapFbo = snapFbo2; snapTex2 = t; snapFbo2 = f;
    snapSwaps = 0;
  }
  glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)snapFboAnt);
  glViewport(snapVpAnt[0], snapVpAnt[1], snapVpAnt[2], snapVpAnt[3]);
  GFX_OTHER_END();
}

void gfx_snap_draw(void) {
  if (!snapTex) return;
  GfxRect r = { 0, 0, NV_SCREEN_W, NV_SCREEN_H };
  gfx_tex_aspect_current = 0.0f;
  gfx_rect(r, snapTex, GFX_SNAP, 0, 0.0f, 1.0f, 0.0f, 0, 0, 0, 1.0f);
}

void gfx_snap_draw_alpha(float alpha) {
  if (!snapTex || alpha <= 0.0f) return;
  GfxRect r = { 0, 0, NV_SCREEN_W, NV_SCREEN_H };
  gfx_tex_aspect_current = 0.0f;
  gfx_rect(r, snapTex, GFX_SNAP, 0, 0.0f, 1.0f, 0.0f, 0, 0, 0,
           alpha > 1.0f ? 1.0f : alpha);
}

void gfx_snap_end(void) {
  if (snapFbo) glDeleteFramebuffers(1, &snapFbo);
  if (snapTex) glDeleteTextures(1, &snapTex);
  if (snapFbo2) glDeleteFramebuffers(1, &snapFbo2);
  if (snapTex2) glDeleteTextures(1, &snapTex2);
  snapFbo = snapTex = snapFbo2 = snapTex2 = 0;
}

// --- icones ------------------------------------------------------------------
static char dirIcons[512];

void gfx_icons_dir(const char *dirArt) {
  snprintf(dirIcons, sizeof dirIcons, "%s/icones", dirArt ? dirArt : ".");
}

void gfx_icon(GfxRect r, const char *name_str, float cr, float cg, float cb, float ca) {
  char cam[600];
  GLuint t;
  if (!name_str || !name_str[0] || !dirIcons[0]) return;
  // ABSOLUTE path: the app's working directory is not the art folder, and
  // with a relative path IMG_Load fails silently and the icon disappears with
  // no error. Same trap already documented in extras_path_brand.
  snprintf(cam, sizeof cam, "%s/%s.png", dirIcons, name_str);
  // Ask by the drawing width: a 38px icon does not need the file's 128, and the
  // per-use ceiling is what keeps the cache out of the red.
  t = tex_get_larg(cam, r.w);
  if (!t) return;
  gfx_tex_aspect_current = 0.0f;   // the file is already square
  gfx_rect(r, t, GFX_BRAND, 0, 0, 0, 0.0f, cr, cg, cb, ca);
}

void gfx_crop(float x, float y, float w, float h) {
  GFX_OTHER_INI();
  if (w <= 0.0f || h <= 0.0f) { glEnable(GL_SCISSOR_TEST); glScissor(0, 0, 0, 0);
                                GFX_OTHER_END(); return; }
  // Two conversions happen here, and nowhere else in the app:
  //
  // 1. glScissor counts from the BOTTOM-left corner; the rest works with y
  //    growing downward.
  // 2. glScissor speaks in BUFFER PIXELS, not layout coordinates. On a retina
  //    screen the buffer is twice the size, and without the scale the clip
  //    covered a quarter of the requested area — the side menu lost its first
  //    two items and the labels came out cut in the middle of the word.
  float ex = (float)screenW / NV_SCREEN_W, ey = (float)screenH / NV_SCREEN_H;
  int yy = (int)((NV_SCREEN_H - (y + h)) * ey);
  glEnable(GL_SCISSOR_TEST);
  glScissor((int)(x * ex), yy, (int)(w * ex), (int)(h * ey));
  GFX_OTHER_END();
}
void gfx_no_crop(void) { glDisable(GL_SCISSOR_TEST); }

// Bar glass. The copy is only 1120x128 layout units; the filter works at
// 280x32. The capsule's animated width never reallocates textures.
#define GLASS_X 400.0f
#define GLASS_W 1120.0f
#define GLASS_H 128.0f
#define GLASS_BW 280
#define GLASS_BH 32
static GLuint glassCopy, glassTex[2], glassFbo[2];
static int glassCopyW, glassCopyH, glassReady, glassFailed;

static void glassTopEnd(void) {
  if (glassCopy) {
    gfx_tex_forget(glassCopy);
    glDeleteTextures(1, &glassCopy);
    glassCopy = 0;
  }
  for (int i = 0; i < 2; i++) {
    if (glassFbo[i]) glDeleteFramebuffers(1, &glassFbo[i]);
    if (glassTex[i]) {
      gfx_tex_forget(glassTex[i]);
      glDeleteTextures(1, &glassTex[i]);
    }
    glassFbo[i] = glassTex[i] = 0;
  }
  glassCopyW = glassCopyH = glassReady = glassFailed = 0;
}

static GLuint glassTexture(int w, int h) {
  GLuint tex;
  glGenTextures(1, &tex);
  glBindTexture(GL_TEXTURE_2D, tex);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA,
               GL_UNSIGNED_BYTE, NULL);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  gfx_tex_forget(0);
  return tex;
}

void gfx_glass_top_capture(void) {
  GLint fbo, vp[4];
  GLboolean mix = glIsEnabled(GL_BLEND), scissor = glIsEnabled(GL_SCISSOR_TEST);
  glassReady = 0;
  if (glassFailed) return;
  glGetIntegerv(GL_FRAMEBUFFER_BINDING, &fbo);
  glGetIntegerv(GL_VIEWPORT, vp);
  if (vp[2] <= 0 || vp[3] <= 0) return;
  int x = (int)floorf(GLASS_X * vp[2] / NV_SCREEN_W);
  int w = (int)ceilf((GLASS_X + GLASS_W) * vp[2] / NV_SCREEN_W) - x;
  int h = (int)ceilf(GLASS_H * vp[3] / NV_SCREEN_H);
  glActiveTexture(GL_TEXTURE0);
  if (glassCopy && (w != glassCopyW || h != glassCopyH))
    glassTopEnd();
  if (!glassCopy) {
    glassCopy = glassTexture(w, h);
    glassCopyW = w; glassCopyH = h;
    for (int i = 0; i < 2; i++) {
      glassTex[i] = glassTexture(GLASS_BW, GLASS_BH);
      glGenFramebuffers(1, &glassFbo[i]);
      glBindFramebuffer(GL_FRAMEBUFFER, glassFbo[i]);
      glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
                             GL_TEXTURE_2D, glassTex[i], 0);
      if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
        glassTopEnd();
        glassFailed = 1;
        glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)fbo);
        return;
      }
    }
    glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)fbo);
  }
  GFX_OTHER_INI();
  glBindTexture(GL_TEXTURE_2D, glassCopy);
  glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0,
                     vp[0] + x, vp[1] + vp[3] - h, w, h);
  gfx_tex_forget(0);
  glDisable(GL_SCISSOR_TEST);
  glDisable(GL_BLEND);
  glViewport(0, 0, GLASS_BW, GLASS_BH);
  GfxRect full = {0, 0, NV_SCREEN_W, NV_SCREEN_H};
  // The two passes flip y twice; the copy keeps the framebuffer orientation,
  // handled explicitly by the composition shader.
  glBindFramebuffer(GL_FRAMEBUFFER, glassFbo[0]);
  gfx_rect(full, glassCopy, GFX_BLUR, 0, 1.35f / GLASS_BW, 0,
            0, 0, 0, 0, 1);
  glBindFramebuffer(GL_FRAMEBUFFER, glassFbo[1]);
  gfx_rect(full, glassTex[0], GFX_BLUR, 0, 0, 1.35f / GLASS_BH,
            0, 0, 0, 0, 1);
  glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)fbo);
  glViewport(vp[0], vp[1], vp[2], vp[3]);
  if (mix) glEnable(GL_BLEND);
  if (scissor) glEnable(GL_SCISSOR_TEST);
  glassReady = 1;
  GFX_OTHER_END();
}

void gfx_glass_top_draw(GfxRect r, float radius) {
  if (!glassReady || r.x < GLASS_X || r.x + r.w > GLASS_X + GLASS_W ||
      r.y < 0 || r.y + r.h > GLASS_H) {
    gfx_color(r, radius, .105f, .108f, .120f, .72f);
    return;
  }
  float sweepAnt = gfx_sweep_current;
  gfx_sweep_current = r.h / GLASS_H;
  gfx_rect(r, glassTex[1], GFX_GLASS_TOP, r.w / GLASS_W,
            (r.x - GLASS_X) / GLASS_W, r.y / GLASS_H,
            radius, 0, 0, 0, 1);
  gfx_sweep_current = sweepAnt;
}

static int createsTarget(int i, int w, int h) {
  glGenTextures(1, &borTex[i]);
  glBindTexture(GL_TEXTURE_2D, borTex[i]);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, w, h, 0, GL_RGB, GL_UNSIGNED_BYTE, NULL);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  gfx_tex_forget(0);  // the bind above was outside gfx_rect
  glGenFramebuffers(1, &borFbo[i]);
  glBindFramebuffer(GL_FRAMEBUFFER, borFbo[i]);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, borTex[i], 0);
  GLenum st = glCheckFramebufferStatus(GL_FRAMEBUFFER);
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  return st == GL_FRAMEBUFFER_COMPLETE;
}

int gfx_blur_start(int w, int h) {
  borW = w; borH = h;
  // 0/1 = detail, 2/3 = home, 4/5 = background of the Settings modals.
  if (!createsTarget(0, w, h) || !createsTarget(1, w, h) ||
      !createsTarget(2, w, h) || !createsTarget(3, w, h) ||
      !createsTarget(4, w, h) || !createsTarget(5, w, h)) {
    gfx_blur_end();
    printf("blur unavailable: going on without it\n");
    return 0;
  }
  return 1;
}
int gfx_blur_available(int via) {
  return via >= 0 && via < 3 && borFbo[via * 2] && borTex[via * 2];
}

// Draws the art on the target and runs the gaussian twice. Only runs when the
// art changes — the result is kept in the texture.
void gfx_blur_generate(int via, unsigned int tex, float texAspect) {
  int a0 = via * 2, a1 = a0 + 1;
  if (via < 0 || via >= 3) return;
  if (!borFbo[a0] || !tex) return;
  GfxRect full = { 0, 0, NV_SCREEN_W, NV_SCREEN_H };
  GFX_OTHER_INI();
  glDisable(GL_BLEND);
  glViewport(0, 0, borW, borH);

  glBindFramebuffer(GL_FRAMEBUFFER, borFbo[a0]);
  gfx_tex_aspect_current = texAspect;
  // Path 2 reads the capture from an FBO, whose texture has the opposite vertical origin.
  gfx_rect(full, tex, GFX_SNAP, 0, 0, via == 2 ? 1.0f : 0.0f,
           0.0f, 0, 0, 0, 1.0f);
  gfx_tex_aspect_current = 0.0f;

  // The step is larger than a texel: with a one-texel step the blur barely
  // covers 4px of the target, which stretched 4x still leaves the image
  // structure visible. On background art, the strong blur hides the details.
  // Behind modals, it must keep the screen recognizable even after the 480x270
  // target is enlarged.
  float step = via == 2 ? 1.2f : NV_BLUR_STEP;
  float px = step / (float)borW, py = step / (float)borH;
  glBindFramebuffer(GL_FRAMEBUFFER, borFbo[a1]);
  gfx_rect(full, borTex[a0], GFX_BLUR, 0, px, 0.0f, 0.0f, 0, 0, 0, 1.0f);
  glBindFramebuffer(GL_FRAMEBUFFER, borFbo[a0]);
  gfx_rect(full, borTex[a1], GFX_BLUR, 0, 0.0f, py, 0.0f, 0, 0, 0, 1.0f);

  glEnable(GL_BLEND);
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  glViewport(0, 0, screenW, screenH);
  GFX_OTHER_END();
}

void gfx_blur_draw(int via, GfxRect r, float alpha) {
  int a0 = via * 2;
  if (via < 0 || via >= 3) return;
  if (!borTex[a0]) return;
  gfx_tex_aspect_current = 0.0f;
  if (via == 2)
    // Modal background: the whole screen, without the art fade used by the Home.
    gfx_rect(r, borTex[a0], GFX_SNAP, 0, 0, 1.0f, 0.0f, 0, 0, 0, alpha);
  else
    gfx_rect(r, borTex[a0], GFX_BG, 0, 0, 0, 0.0f, 0, 0, 0, alpha);
}

void gfx_blur_end(void) {
  for (int i = 0; i < 6; i++) {
    if (borFbo[i]) { glDeleteFramebuffers(1, &borFbo[i]); borFbo[i] = 0; }
    if (borTex[i]) { glDeleteTextures(1, &borTex[i]); borTex[i] = 0; }
  }
}

// --- BLURRED THUMBNAIL (blurUnwatchedEpisodes, #133) -------------------------
//
// The "Desfocar nao assistidos" (blur unwatched) setting was read from the
// account and from the Settings screen and WAS NOT USED ANYWHERE:
// settings_blur_not_watched() had only one caller, the account test. On
// the LG, on the Mac and on Tizen the card came out sharp.
//
// WHY THIS WAY, and not a blur shader straight on the card: a per-pixel 2D
// kernel would cost dozens of texture reads on each of the 640x414 pixels of
// each card, every frame — and the detail page is already the screen that
// runs near the fill limit (see gfx_fill). Not even mipmap with bias works:
// on Tizen WebGL 1 refuses a pyramid on an NPOT texture (tex_cache.c), and
// the episode still is almost never a power of two.
//
// Here the art is reduced ONCE to a 96x54 target by the two GFX_BLUR passes
// that the detail background already uses, and the result is kept. In the
// frame, the card draws that tiny texture stretched with linear filtering:
// the same cost as a sharp card. Generation is two 96x54 quads, limited to
// NV_DESF_BY_FRAME per frame.
#define NV_DESF_W 96
#define NV_DESF_H 54
#define NV_DESF_N 16            // visible cards + margin for scrolling
#define NV_DESF_BY_FRAME 2
// Gaussian step in target texels. With 9 samples the blur reaches
// +-4 steps: 1.6 * 4 / 96 = ~6.7% of the width on each side, ~43 px on a 640
// card. The still's face and text vanish; the color and composition remain.
#define NV_DESF_STEP 1.6f

typedef struct { GLuint src, tex; unsigned long key2, use; } Desf;
static Desf desf[NV_DESF_N];
static GLuint desfFbo = 0, desfTmp = 0;
static int desfFailed = 0;
static unsigned long desfClock = 0;

static unsigned long desfHash(const char *s) {
  unsigned long h = 5381;
  if (s) while (*s) h = h * 33u + (unsigned char)*s++;
  return h;
}

static void desfForgetSource(GLuint tex) {
  for (int i = 0; i < NV_DESF_N; i++)
    if (desf[i].src == tex) { desf[i].src = 0; desf[i].key2 = 0; }
}

static GLuint desfNewTex(void) {
  GLuint t = 0;
  glGenTextures(1, &t);
  glBindTexture(GL_TEXTURE_2D, t);
  // RGBA and not RGB: it is the only format WebGL 1 GUARANTEES renderable.
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, NV_DESF_W, NV_DESF_H, 0, GL_RGBA,
               GL_UNSIGNED_BYTE, NULL);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  gfx_tex_forget(0);  // the bind above was outside gfx_rect
  return t;
}

static int desfPrepare(void) {
  GLenum st;
  if (desfFbo) return 1;
  if (desfFailed) return 0;
  desfTmp = desfNewTex();
  glGenFramebuffers(1, &desfFbo);
  glBindFramebuffer(GL_FRAMEBUFFER, desfFbo);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, desfTmp, 0);
  st = glCheckFramebufferStatus(GL_FRAMEBUFFER);
  if (st != GL_FRAMEBUFFER_COMPLETE) {
    printf("[blur] thumbnail target incomplete (0x%x): cards without blur\n",
           (unsigned)st);
    fflush(stdout);
    desfFailed = 1;
    desfEnd();
    return 0;
  }
  return 1;
}

GLuint gfx_blurred(GLuint src, const char *key2) {
  unsigned long h = desfHash(key2);
  int i, vacant = -1;
  if (!src) return 0;
  desfClock++;
  for (i = 0; i < NV_DESF_N; i++)
    if (desf[i].tex && desf[i].src == src && desf[i].key2 == h) {
      desf[i].use = desfClock;
      return desf[i].tex;
    }
  if (desfGeneratedFrame >= NV_DESF_BY_FRAME) return 0;
  // Free slot: first one without a source, otherwise the least recently used.
  for (i = 0; i < NV_DESF_N; i++)
    if (!desf[i].src) { vacant = i; break; }
  if (vacant < 0) {
    vacant = 0;
    for (i = 1; i < NV_DESF_N; i++)
      if (desf[i].use < desf[vacant].use) vacant = i;
  }
  {
    GLint fboAnt = 0, vp[4];
    GLboolean scissor = glIsEnabled(GL_SCISSOR_TEST);
    GLboolean mix = glIsEnabled(GL_BLEND);
    GLuint dst;
    float aspAnt = gfx_tex_aspect_current;
    GfxRect full = { 0, 0, NV_SCREEN_W, NV_SCREEN_H };
    // State read from GL on purpose, and only here: the card may be being
    // drawn inside the home snapshot or under gfx_crop, and blindly going
    // back to framebuffer 0 with the screen viewport would break both.
    // Costs one glGet per NEW thumbnail, not per frame.
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &fboAnt);
    glGetIntegerv(GL_VIEWPORT, vp);
    if (!desfPrepare()) { glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)fboAnt); return 0; }
    if (!desf[vacant].tex) desf[vacant].tex = desfNewTex();
    dst = desf[vacant].tex;
    GFX_OTHER_INI();
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_BLEND);
    glViewport(0, 0, NV_DESF_W, NV_DESF_H);
    gfx_tex_aspect_current = 0.0f;   // the WHOLE art, stretched; the card crops afterward
    // Pass 1: horizontal, reading the original art and already reducing. Writing
    // to an FBO flips the y axis (see GFX_SNAP); pass 2 flips it again, and
    // the result comes out upright for GFX_CARD, like ordinary art.
    glBindFramebuffer(GL_FRAMEBUFFER, desfFbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, desfTmp, 0);
    gfx_rect(full, src, GFX_BLUR, 0, NV_DESF_STEP / (float)NV_DESF_W, 0.0f,
             0.0f, 0, 0, 0, 1.0f);
    // Pass 2: vertical, from the intermediate to the stored texture.
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, dst, 0);
    gfx_rect(full, desfTmp, GFX_BLUR, 0, 0.0f, NV_DESF_STEP / (float)NV_DESF_H,
             0.0f, 0, 0, 0, 1.0f);
    gfx_tex_aspect_current = aspAnt;
    glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)fboAnt);
    glViewport(vp[0], vp[1], vp[2], vp[3]);
    if (mix) glEnable(GL_BLEND);
    if (scissor) glEnable(GL_SCISSOR_TEST);
    GFX_OTHER_END();
  }
  desf[vacant].src = src;
  desf[vacant].key2 = h;
  desf[vacant].use = desfClock;
  desfGeneratedFrame++;
  return desf[vacant].tex;
}

static void desfEnd(void) {
  for (int i = 0; i < NV_DESF_N; i++) {
    if (desf[i].tex) { gfx_tex_forget(desf[i].tex); glDeleteTextures(1, &desf[i].tex); }
    desf[i].tex = desf[i].src = 0; desf[i].key2 = desf[i].use = 0;
  }
  if (desfFbo) { glDeleteFramebuffers(1, &desfFbo); desfFbo = 0; }
  if (desfTmp) { gfx_tex_forget(desfTmp); glDeleteTextures(1, &desfTmp); desfTmp = 0; }
}

// ONE SHARED CLOCK, not one per picture: the spotlight, its crossfade partner
// and the title page that grows out of it all sample the same moment, so a
// switch never makes the art jump. The two periods do not divide each other,
// so the path takes minutes to repeat. The pan never exceeds the slack the
// zoom leaves, so no edge of the picture can show.
void gfx_drift(int on) {
  gfx_drift_current[0] = gfx_drift_current[1] = gfx_drift_current[2] = 0.0f;
  if (!on) return;
  double t = (double)SDL_GetTicks() / 1000.0;
  double shrink = 0.045 - 0.035 * cos(t * 2.0 * M_PI / 52.0);   // 1% .. 8%
  gfx_drift_current[2] = (float)shrink;
  gfx_drift_current[0] = (float)(shrink * 0.42 * sin(t * 2.0 * M_PI / 71.0));
  gfx_drift_current[1] = (float)(shrink * 0.22 * sin(t * 2.0 * M_PI / 97.0));
}
