#include "gfx.h"
#include "tex_cache.h"
#include <SDL2/SDL.h>
#include "layout.h"
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "anim.h"
#include "corviva.h"

// One program per mode, and the uniforms of each: the locations do NOT coincide
// between programs, so storing only one set would return garbage in the second
// shader that used the same variable.
typedef struct {
  GLuint prog;
  GLint rect, tela, tex, foco, par, raio, cor, asp, texAsp, forcarCover, borda, varre, fundo,
        grad0, grad1, grad2, tempo, reg0, reg1, reg2, reg3, vaza;
  GLint alt;     // uAlt: height of the rect in target pixels (the 1 px ramp of the SDF)
  GLint margem;  // VS's uMargem: 1 px of slack on the quad of the SDF modes
  float altAtual, margemAtual;  // the last value sent: only calls GL if it changes
} Programa;
static Programa progs[GFX_NMODOS];
static int progAtual = -1;
// Aspect ratio of the current texture, for "cover". It is global because drawing is
// immediate: whoever calls sets it before each textured rect.
float gfx_tex_aspect_atual = 0.0f;
float gfx_card_forcar_cover_atual = 0.0f;
// 1 = draw the light rim that marks the focused poster; 0 = do not draw.
// It lives here, and not in a gfx_rect parameter, for the same reason as the texture
// aspect: there are dozens of calls and the answer is the same for all of them within the
// same frame. Whoever sets it is the screen, from the person's setting.
float gfx_borda_foco_atual = 1.0f;
// Offset of the specular strip of the focused poster (revela.h): 0 = at the
// resting place. Same regime as the rim: global, and whoever touches it returns it to 0.
float gfx_varre_atual = 0.0f;
float gfx_opacidade_grupo = 1.0f;
// Real size of the screen target (on retina, larger than 1920x1080). Stored here
// because every return from an FBO needs to restore the viewport with it.
static int telaW = (int)NV_TELA_W, telaH = (int)NV_TELA_H;
void gfx_tamanho_alvo(int w, int h) { telaW = w; telaH = h; }

static GLuint snapFbo = 0, snapTex = 0;
static int snapW = 0, snapH = 0;
// The screen target stored while drawing goes to the snapshot: gfx_recorte
// converts layout to pixels by the size of the TARGET, and with the screen's the clip
// of a row landed in the wrong place of the FBO.
static int snapTelaW = 0, snapTelaH = 0, snapAtivo = 0;
// It is the target that was bound before: goes back to IT, and not to 0. Same
// discipline as gfx_desfocado — whoever draws the screen into an FBO (the
// capture tests with a hidden window) does not lose the target in the middle of the frame.
static GLint snapFboAnt = 0, snapVpAnt[4];
// Two targets: the Gaussian blur is separable, so one pass writes to the
// second and the other goes back to the first.
static GLuint borFbo[6] = {0}, borTex[6] = {0};
static int borW = 0, borH = 0;

static const char *VS =
  NV_GLSL_PREFIXO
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
  // step when the rect moves by a fraction) and the GFX_ANEL, which was centered on the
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
static const char *FS_CABECA =
  NV_GLSL_PREFIXO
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
  // NV_COR_FUNDO_R), and a hardcoded ramp would leave a seam where the art ends.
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
  // any size (see borda() in FS_SDF).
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
// borda(d) is the coverage with a ONE-PIXEL ramp centered on the edge. It was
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
static const char *FS_COVER =
  "vec2 cover(vec2 uv){\n"
  "  if (uTexAsp <= 0.0) return uv;\n"
  "  float ra = uAspect / uTexAsp;\n"
  "  if (ra > 1.0) uv.y = (uv.y - 0.5) / ra + 0.5;\n"
  "  else          uv.x = (uv.x - 0.5) * ra + 0.5;\n"
  "  return uv;\n"
  "}\n";

static const char *FS_CORPO[GFX_NMODOS] = {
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
  // uVarre = the LIGHT ENTERING (revela.h): the strip is born outside the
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

  // GFX_SOMBRA — mancha difusa atras do item em foco
  "void main(){\n"
  "  float d = sdf(vUv, uRaio, uAspect);\n"
  // SPOT WITH RADIAL FALLOFF: 1 at the center, 0 at the rectangle's edge, with the
  // curve squared so the light dies slowly. It was smoothstep(0.22,-0.03,d)
  // — a solid disc with 20% penumbra, which on the profiles screen came out like
  // a colored slab. The color comes from uCor (black = shadow; a profile's color
  // = ambient light in perfilsel.c). There was no caller in src/ before this.
  "  float t = clamp(-d * 2.0, 0.0, 1.0);\n"
  "  gl_FragColor = nv_dither(uCor.rgb, t * t * uFoco * uCor.a);\n"
  "}\n",

  // GFX_COR — retangulo/pilula de cor solida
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
  // GFX_DETALHE.
  "  if (uPar.x > 0.5) { gl_FragColor = nv_dither(bg, clamp(ah + av - ah*av, 0.0, 1.0) * uCor.a); return; }\n"
  "  if (uVaza > 0.5) { gl_FragColor = nv_dither(c, uCor.a * (1.0 - clamp(ah + av - ah*av, 0.0, 1.0))); return; }\n"
  "  c = mix(c, bg, clamp(ah + av - ah*av, 0.0, 1.0));\n"
  "  gl_FragColor = nv_dither(c, uCor.a);\n"
  "}\n",

  // GFX_VEU — darkens the bottom AND the left, where the overlaid text sits
  "void main(){\n"
  "  float m = borda(sdf(vUv, uRaio, uAspect));\n"
  "  if (m <= 0.001) discard;\n"
  "  float gb = smoothstep(0.34, 1.0, vUv.y);\n"
  "  float ge = smoothstep(0.62, 0.0, vUv.x) * 0.78;\n"
  "  gl_FragColor = nv_dither(vec3(0.0), clamp(gb+ge-gb*ge,0.0,1.0)*uCor.a*m);\n"
  "}\n",

  // GFX_TEXTO — the letter's shape comes from the texture's ALPHA, never from RGB
  "void main(){\n"
  "  vec4 g = texture2D(uTex, vUv);\n"
  "  gl_FragColor = vec4(g.rgb, g.a * uCor.a);\n"
  "}\n",

  // GFX_FUNDO — art blurred by mipmap (uFoco carries the bias), with the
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

  // GFX_VEU_TOPO — top-to-bottom gradient, under the fixed header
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
  // desktop GL ignores precision (simulation in tests/protetor_precisao.c).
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

  // GFX_DETALHE — backdrop of the title screen, already with the vignette.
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

  // GFX_HERO_CHEIO — hero filling the entire screen.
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
  "void main(){\n"
  "  vec3 c = texture2D(uTex, clamp(cover(vUv), 0.0, 1.0)).rgb;\n"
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
  "  if (uPar.x > 0.5) { gl_FragColor = nv_dither(bg, clamp(ah + av - ah*av, 0.0, 1.0) * uCor.a); return; }\n"
  "  if (uVaza > 0.5) { gl_FragColor = nv_dither(c, uCor.a * (1.0 - clamp(ah + av - ah*av, 0.0, 1.0))); return; }\n"
  "  c = mix(c, bg, clamp(ah + av - ah*av, 0.0, 1.0));\n"
  "  gl_FragColor = nv_dither(c, uCor.a);\n"
  "}\n",

  // GFX_ANEL — outline, solid or dashed, with no inside.
  //
  // It exists because the "unwatched episode" badge on the title page is a
  // RING, and with GFX_COR it came out as a gray disc. Painting the inside in the background color does not
  // solve it: there the veil is at 0.06 and the background shows through it, so the
  // "plug" would be visible as a lighter stain.
  //
  // The existing SDF gives the signed distance to the edge; a ring is
  // simply `abs(d) < espessura`. So this mode costs the same as
  // GFX_COR and serves a rounded rectangle just as well as a circle (radius
  // 0.5 on the shorter side = circle).
  //
  // Parameters, reusing uPar to avoid creating a new uniform:
  //   uPar.x = stroke thickness, on the same normalized scale as uRaio
  //            (fraction of the rect's HEIGHT: 2 px = 2.0/r.h — gfx_anel does the math)
  //   uPar.y = number of dotted-line strokes; 0 (or <0.5) = continuous ring
  //
  // THE STROKE STAYS INSIDE THE RECT, from d = -esp to d = 0, with a 1 px ramp
  // on both edges. It was `smoothstep(esp, esp*0.55, abs(d))`: a stroke CENTERED
  // on the edge, with the outer half falling outside the quad. On the straight sides that
  // half was clipped (leaving the inner side, with the outer edge hard) and
  // at the corners it showed. Measured: on the "Depois" pill (56 px, 1.5 px
  // stroke) one pixel line on the straight and two on the diagonal of the curve; on the
  // 3 px ring of Reproduzir, 2.3 px on the straight and 4.4 px at 45 degrees. It is the same
  // "squircle" that agendaui.c and salvospainel.c describe on a circle: straight
  // on all four sides (the quad's clip) and full on the diagonals. And the ramp was
  // 45% of the thickness: below ~2 px it was under 1 px and got jagged.
  // Now the thickness is the same along the whole outline and equal to the one asked for, and the outer edge
  // of the ring coincides with the rect's: ring and fill drawn on the same
  // rect give ONE edge only. A ring outside another piece: gfx_anel_fora.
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

  // GFX_OLHO — the "mark as watched" eye.
  //
  // The lens is the INTERSECTION of two large-radius discs offset up
  // and down; it is the classic construction of the almond shape, and comes out
  // cheaper (two distances) than trying two Bezier arcs. The outline is
  // `abs(d) < esp`, as in GFX_ANEL, and the iris is a filled disc in the center.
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

  // GFX_FONTES — three stacked bars, the bottom one shorter: it is the symbol of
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

  // GFX_MARCA — the shape comes from the ALPHA, the color from uCor. See the note in gfx.h.
  "void main(){\n"
  "  float m = texture2D(uTex, vUv).a;\n"
  "  gl_FragColor = vec4(uCor.rgb, uCor.a * m);\n"
  "}\n",

  // GFX_VEU_BAIXO — pure vertical, transparent at the top. See the note in gfx.h.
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

  // GFX_RETRATO: preserves the vertical framing of the profile still and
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

  // GFX_DISCO: circular fill with antialiasing. Sitting behind the avatar it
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

  // GFX_VEU_CARD — the five-stop ramp of the episode card, per pixel.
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
  "  gl_FragColor = nv_dither(uCor.rgb, uCor.a * g * m);\n"
  "}\n",

  // GFX_BRILHO_TOPO — light highlight at the top, per-pixel ramp, card corners.
  //
  // The ramp is the smoothstep SQUARED, for the same reason written in
  // GFX_VEU_BAIXO: with a linear ramp the eye sees the second derivative and
  // a seam shows up where it starts — which is exactly the "streak" that a
  // flat rectangle already made, just weaker.
  "void main(){\n"
  "  float d = sdf(vUv, uRaio, uAspect);\n"
  "  float m = borda(d);\n"
  "  if (m <= 0.001) discard;\n"
  "  float t = 1.0 - smoothstep(0.0, max(uPar.x, 0.001), vUv.y);\n"
  "  gl_FragColor = nv_dither(uCor.rgb, uCor.a * t * t * m);\n"
  "}\n",

  // GFX_ARTE — the texture intact, clipped by the corners. See the note in gfx.h.
  "void main(){\n"
  "  float m = borda(sdf(vUv, uRaio, uAspect));\n"
  "  if (m <= 0.001) discard;\n"
  "  vec4 t = texture2D(uTex, vUv);\n"
  "  gl_FragColor = vec4(t.rgb, t.a * uCor.a * m);\n"
  "}\n",

  // GFX_LUZ — the radial falloff of GFX_SOMBRA, attached to the panel corners.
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

  // GFX_SINO — small bell outline resolved in the fragment shader. It is used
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

  // GFX_ESQUELETO — the LOADING card: the #2C2C2C surface with a light band
  // that crosses the SCREEN (not each card on its own). uPar.x = where the wave
  // is, as a fraction of the screen width; uPar.y = x of the card, same
  // fraction; uFoco = width of the card, likewise. This way the cards in a row
  // light up in sequence, like a single light passing by, and the math is the
  // same as GFX_COR plus one exp — no extra drawing.
  "void main(){\n"
  "  float m = borda(sdf(vUv, uRaio, uAspect));\n"
  "  if (m <= 0.001) discard;\n"
  "  float x = uPar.y + vUv.x * uFoco + (1.0 - vUv.y) * 0.05 - uPar.x;\n"
  "  float b = exp(-x*x*70.0);\n"
  "  gl_FragColor = vec4(uCor.rgb + b * 0.05, uCor.a * m);\n"
  "}\n",

  // GFX_LINHA — distance to the segment; smooth core and quadratic halo. All in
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

  // GFX_CEU — cell hash without sine (the sine of a large number in mediump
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

  // GFX_COR_GRAD — GFX_COR with the three gradient stops in place of the color.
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

  // GFX_ANEL_GRAD — the GFX_ANEL ring with the gradient ROTATING around it:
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

  // GFX_AMBIENTE — four region lights, large and soft, breathing.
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

  // GFX_VIDRO_TOPO: uPar indica a origem na faixa capturada; foco/varre,
  // seu tamanho. A arte de tras participa da cor do vidro a cada quadro.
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
};

// Each body declares what it uses; assembling only what is needed keeps the shader lean.
static const struct { int sdf, cover; } PRECISA[GFX_NMODOS] = {
  {1,1}, {1,0}, {1,0}, {0,1}, {1,0}, {0,0}, {0,0}, {0,0}, {0,0}, {0,0}, {0,0},
  {0,1}, {0,1},
  {1,0},   /* GFX_ANEL */
  {0,0},   /* GFX_OLHO    — own SDF, not the rectangle's */
  {0,0},   /* GFX_FONTES  — idem */
  {0,0},   /* GFX_MARCA   — only the texture alpha: no SDF, no cover */
  {0,0},   /* GFX_VEU_BAIXO — degrade vertical puro */
  {0,0},   /* GFX_SOCIAL */
  {0,1},   /* GFX_AVATAR */
  {0,0},   /* GFX_RETRATO */
  {0,0},   /* GFX_DISCO */
  {0,0},   /* GFX_EDITORIAL */
  {1,0},   /* GFX_VEU_CARD — needs the SDF: the veil follows the card corners */
  {1,0},   /* GFX_BRILHO_TOPO — same, and for the same reason */
  {1,0},   /* GFX_ARTE — SDF for the corners; without cover, the art is not cropped */
  {1,0},   /* GFX_LUZ — SDF for the panel corners */
  {0,0},   /* GFX_SINO — vector glyph, no texture and no rectangle SDF */
  {1,0}    /* GFX_ESQUELETO — SDF for the card corners */,
  {0,0},   /* GFX_LINHA — distance to the segment, no rectangle SDF */
  {0,0},   /* GFX_CEU — procedural, sem textura */
  {1,0},   /* GFX_COR_GRAD — SDF do GFX_COR */
  {1,0},   /* GFX_ANEL_GRAD — SDF do GFX_ANEL */
  {0,0},   /* GFX_AMBIENTE — procedural, tela cheia */
  {1,0}    /* GFX_VIDRO_TOPO — mascara arredondada */
};

static GLuint compila(GLenum tipo, const char *src) {
  GLuint s = glCreateShader(tipo);
  glShaderSource(s, 1, &src, NULL);
  glCompileShader(s);
  GLint ok = 0; glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
  if (!ok) { char log[700]; glGetShaderInfoLog(s, 700, NULL, log); printf("gfx shader: %s\n", log); }
  return s;
}

int gfx_iniciar(void) {
  GLuint vs = compila(GL_VERTEX_SHADER, VS);
  char fonte[6000];
  for (int m = 0; m < GFX_NMODOS; m++) {
    snprintf(fonte, sizeof fonte, "%s%s%s%s", FS_CABECA,
             PRECISA[m].sdf ? FS_SDF : "", PRECISA[m].cover ? FS_COVER : "",
             FS_CORPO[m]);
    GLuint p = glCreateProgram();
    glAttachShader(p, vs);
    glAttachShader(p, compila(GL_FRAGMENT_SHADER, fonte));
    glBindAttribLocation(p, 0, "aPos");
    glLinkProgram(p);
    GLint ok = 0; glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) { char log[700]; glGetProgramInfoLog(p, 700, NULL, log);
               printf("gfx link modo %d: %s\n", m, log); return 0; }
    progs[m].prog = p;
    progs[m].rect = glGetUniformLocation(p, "uRect");
    progs[m].tela = glGetUniformLocation(p, "uTela");
    progs[m].tex  = glGetUniformLocation(p, "uTex");
    progs[m].foco = glGetUniformLocation(p, "uFoco");
    progs[m].par  = glGetUniformLocation(p, "uPar");
    progs[m].raio = glGetUniformLocation(p, "uRaio");
    progs[m].cor  = glGetUniformLocation(p, "uCor");
    progs[m].asp  = glGetUniformLocation(p, "uAspect");
    progs[m].texAsp = glGetUniformLocation(p, "uTexAsp");
    progs[m].forcarCover = glGetUniformLocation(p, "uForceCover");
    progs[m].borda  = glGetUniformLocation(p, "uBorda");
    progs[m].varre  = glGetUniformLocation(p, "uVarre");
    progs[m].fundo  = glGetUniformLocation(p, "uFundo");
    progs[m].grad0  = glGetUniformLocation(p, "uGrad0");
    progs[m].grad1  = glGetUniformLocation(p, "uGrad1");
    progs[m].grad2  = glGetUniformLocation(p, "uGrad2");
    progs[m].tempo  = glGetUniformLocation(p, "uTempo");
    progs[m].reg0   = glGetUniformLocation(p, "uReg0");
    progs[m].reg1   = glGetUniformLocation(p, "uReg1");
    progs[m].reg2   = glGetUniformLocation(p, "uReg2");
    progs[m].reg3   = glGetUniformLocation(p, "uReg3");
    progs[m].vaza   = glGetUniformLocation(p, "uVaza");
    progs[m].alt    = glGetUniformLocation(p, "uAlt");
    progs[m].margem = glGetUniformLocation(p, "uMargem");
    progs[m].altAtual = -1.0f;
    progs[m].margemAtual = 0.0f;   // the default of a freshly linked uniform is 0
    glUseProgram(p);
    glUniform2f(progs[m].tela, NV_TELA_W, NV_TELA_H);
    glUniform1i(progs[m].tex, 0);
  }
  glUseProgram(progs[GFX_CARD].prog);
  progAtual = GFX_CARD;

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

static void desfEncerrar(void);
static void vidroTopoEncerrar(void);
void gfx_encerrar(void) {
  desfEncerrar();
  vidroTopoEncerrar();
  for (int m = 0; m < GFX_NMODOS; m++)
    if (progs[m].prog) { glDeleteProgram(progs[m].prog); progs[m].prog = 0; }
  progAtual = -1;
}

// Last texture seen at bind. The driver even ignores a rebind of the same
// name, but only after paying for the call entry — and in a frame full of
// text the SAME glyph texture is drawn several times in a row.
static GLuint texAtual = 0;

// Call when a texture is destroyed (the name may be reused by
// glGenTextures) or when someone called glBindTexture outside gfx_rect
// (art upload, glyph raster) — in both cases the cache would lie.
// tex = 0 means "forget everything": it is what the uploads use.
static void desfEsquecerFonte(GLuint tex);
void gfx_tex_esquecer(GLuint tex) {
  if (tex == 0 || texAtual == tex) texAtual = 0;
  // Art texture about to be destroyed: its blurred copy stops being valid,
  // because the name may come back from glGenTextures with ANOTHER image.
  if (tex) desfEsquecerFonte(tex);
}

int    gfx_n_rect = 0, gfx_n_prog = 0, gfx_n_bind = 0, gfx_n_outros = 0;
double gfx_ms_rect = 0.0, gfx_ms_outros = 0.0;
// FILL SUBMITTED in the frame, in full screens (1920x1080 = 1.0).
// On this Mali the cost is per fragment, not per call: the note at the top of
// this file says TWO full-screen layers dropped the frame to ~40fps.
// Without counting the area, "how many full layers does this screen have" is
// a guess — with the counter it is a per-frame measurement.
double gfx_fill = 0.0;
int    gfx_n_cheio = 0;   // draws covering >= 50% of the screen
static double gfxFreqMs = 0.0;
static int desfGeradosQuadro = 0;   // ver gfx_desfocado
void gfx_novo_quadro(void) {
  gfx_n_rect = gfx_n_prog = gfx_n_bind = gfx_n_outros = 0;
  gfx_ms_rect = gfx_ms_outros = 0.0;
  gfx_fill = 0.0; gfx_n_cheio = 0;
  desfGeradosQuadro = 0;
}
// Clock for the GL points that are NOT gfx_rect: scissor, snapshot FBO and the
// three blur passes. On a tile-based GPU switching render target in the
// middle of the frame forces a tile flush — and it is the natural suspect for
// the CPU cost left inside app_desenhar after discounting gfx_rect and text.
#define GFX_OUTRO_INI() \
  if (gfxFreqMs == 0.0) gfxFreqMs = 1000.0 / (double)SDL_GetPerformanceFrequency(); \
  Uint64 tO_ = SDL_GetPerformanceCounter()
#define GFX_OUTRO_FIM() do { \
  gfx_ms_outros += (double)(SDL_GetPerformanceCounter() - tO_) * gfxFreqMs; \
  gfx_n_outros++; } while (0)

void gfx_rect(GfxRect r, GLuint tex, GfxModo modo, float foco,
              float parx, float pary, float raio,
              float cr, float cg, float cb, float ca) {
  if ((int)modo < 0 || (int)modo >= GFX_NMODOS) return;
  // THE HIGHLIGHT COLOR IS THE SIGNATURE. With the gradient on, every rectangle
  // or ring painted EXACTLY with the live highlight (the three floats that
  // ajustes_acento returned, with no math in between) is a highlight surface,
  // and becomes a gradient here. Whoever darkens or mixes the highlight
  // (ar*0.8) does not match and stays flat, which is right: that is already
  // another color. Three comparisons per rectangle, and only with the
  // gradient on.
  if (nv_grad_ativo && (modo == GFX_COR || modo == GFX_ANEL) &&
      cr == nv_acento_viva[0] && cg == nv_acento_viva[1] && cb == nv_acento_viva[2])
    modo = modo == GFX_COR ? GFX_COR_GRAD : GFX_ANEL_GRAD;
  if (gfxFreqMs == 0.0) gfxFreqMs = 1000.0 / (double)SDL_GetPerformanceFrequency();
  (void)gfxFreqMs;
#ifdef NV_PERF_FINO
  Uint64 t0 = SDL_GetPerformanceCounter();
#endif
  gfx_n_rect++;
  { float area = (r.w * r.h) / (NV_TELA_W * NV_TELA_H);
    gfx_fill += area;
    if (area >= 0.5f) gfx_n_cheio++; }
  Programa *P = &progs[modo];
  if (progAtual != (int)modo) { glUseProgram(P->prog); progAtual = (int)modo; gfx_n_prog++; }
  // A uniform that the mode's shader does not declare comes back as -1 from the
  // link; passing -1 to glUniform is a valid no-op but still pays the GL call
  // traversal. In a typical home frame there are hundreds of gfx_rect, most in
  // modes that do not use focus/parallax/texAsp, so the cheap test here spares
  // the expensive call.
  glUniform4f(P->rect, r.x, r.y, r.w, r.h);
  if (P->foco >= 0)   glUniform1f(P->foco, foco);
  if (P->par >= 0)    glUniform2f(P->par, parx, pary);
  if (P->raio >= 0)   glUniform1f(P->raio, raio);
  if (P->asp >= 0)    glUniform1f(P->asp, r.h > 0 ? r.w / r.h : 1.0f);
  if (P->texAsp >= 0) glUniform1f(P->texAsp, gfx_tex_aspect_atual);
  if (P->forcarCover >= 0) glUniform1f(P->forcarCover, gfx_card_forcar_cover_atual);
  if (P->borda >= 0)  glUniform1f(P->borda, gfx_borda_foco_atual);
  if (P->varre >= 0)  glUniform1f(P->varre, gfx_varre_atual);
  // Only the three ramp modes declare uFundo: it is one call per highlight or
  // detail background drawn, not per rectangle.
  if (P->fundo >= 0)  glUniform3f(P->fundo, NV_COR_FUNDO_R, NV_COR_FUNDO_G, NV_COR_FUNDO_B);
  // Live color: only the modes that declare it (gradient, light, ramps) pay for the call.
  if (P->grad0 >= 0) {
    glUniform3fv(P->grad0, 1, nv_grad_viva[0]);
    glUniform3fv(P->grad1, 1, nv_grad_viva[1]);
    glUniform3fv(P->grad2, 1, nv_grad_viva[2]);
  }
  if (P->tempo >= 0)  glUniform1f(P->tempo, nv_tempo_viva);
  if (P->reg0 >= 0) {
    glUniform3fv(P->reg0, 1, nv_ambiente_viva[0]);
    glUniform3fv(P->reg1, 1, nv_ambiente_viva[1]);
    glUniform3fv(P->reg2, 1, nv_ambiente_viva[2]);
    glUniform3fv(P->reg3, 1, nv_ambiente_viva[3]);
  }
  if (P->vaza >= 0)   glUniform1f(P->vaza, nv_ambiente_forca > 0.001f ? 1.0f : 0.0f);
  // Height in pixels of the TARGET (the layout is 1920x1080; on retina or in a
  // snapshot the target has another size): the SDF edge ramp measures 1 px of it.
  //
  // SHARP-CORNER RECTANGLE (radius 0) STAYS AS IT WAS: edge on the pixel, no
  // margin or ramp (huge uAlt = step). A 1 px line, clock hand and divider
  // fall on fractional positions; with the ramp they become two half-strength
  // lines — blurry. Only the curve needs antialiasing.
  // The two values are cached per program: a row of identical cards does not
  // repeat the call.
  { float alt = r.h * (float)telaH / NV_TELA_H, mg = 0.0f;
    if (PRECISA[modo].sdf) {
      if (raio > 0.0f) mg = 1.0f; else alt = 8192.0f;
    }
    if (P->alt >= 0 && alt != P->altAtual) { glUniform1f(P->alt, alt); P->altAtual = alt; }
    if (P->margem >= 0 && mg != P->margemAtual) { glUniform1f(P->margem, mg); P->margemAtual = mg; } }
  if (P->cor >= 0)    glUniform4f(P->cor, cr, cg, cb, ca * gfx_opacidade_grupo);
  if (tex && tex != texAtual) {
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, tex);
    texAtual = tex;
    gfx_n_bind++;
  }
  glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
#ifdef NV_PERF_FINO
  gfx_ms_rect += (double)(SDL_GetPerformanceCounter() - t0) * gfxFreqMs;
#endif
}

void gfx_cor(GfxRect r, float raio, float cr, float cg, float cb, float ca) {
  gfx_rect(r, 0, GFX_COR, 0, 0, 0, raio, cr, cg, cb, ca);
}
// THE "IMMERSIVE DYNAMICS" LIGHT IS BAKED INTO A SMALL FRAME. MEASURED on the
// owner's C9 on 26/09/2026: with the theme on, the idle home dropped to 34 fps,
// worst frame 50 ms — GFX_AMBIENTE ran four smoothsteps, a hash and highp on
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
// detail's gfx_cor with the same alpha), so painting background+light with the
// caller's alpha gives the same result.
#define AMB_W 320
#define AMB_H 180
static GLuint ambFbo, ambTex;
static int ambFalhou;
static float ambChave[20];

static int ambPreparar(void) {
  GLenum st;
  if (ambFbo) return 1;
  if (ambFalhou) return 0;
  glGenTextures(1, &ambTex);
  glBindTexture(GL_TEXTURE_2D, ambTex);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, AMB_W, AMB_H, 0, GL_RGB, GL_UNSIGNED_BYTE, NULL);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  gfx_tex_esquecer(0);  // the bind above was outside gfx_rect
  glGenFramebuffers(1, &ambFbo);
  glBindFramebuffer(GL_FRAMEBUFFER, ambFbo);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, ambTex, 0);
  st = glCheckFramebufferStatus(GL_FRAMEBUFFER);
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  if (st != GL_FRAMEBUFFER_COMPLETE) {
    printf("[cor] luz imersiva sem quadro pequeno (fbo 0x%x): desenho direto\n", st);
    glDeleteFramebuffers(1, &ambFbo); glDeleteTextures(1, &ambTex);
    ambFbo = ambTex = 0; ambFalhou = 1;
    return 0;
  }
  memset(ambChave, 0, sizeof ambChave);
  ambChave[0] = -1.0f;
  return 1;
}

static void ambAssar(void) {
  float k[20];
  int i, j, n = 0;
  GLint fboAnt, vpAnt[4];
  int twAnt = telaW, thAnt = telaH;
  GfxRect tela = { 0, 0, NV_TELA_W, NV_TELA_H };
  k[n++] = floorf(nv_tempo_viva * 12.0f);
  k[n++] = nv_ambiente_forca;
  k[n++] = NV_COR_FUNDO_R; k[n++] = NV_COR_FUNDO_G; k[n++] = NV_COR_FUNDO_B;
  for (i = 0; i < 4; i++) for (j = 0; j < 3; j++) k[n++] = nv_ambiente_viva[i][j];
  if (!memcmp(k, ambChave, sizeof(float) * (size_t)n)) return;
  memcpy(ambChave, k, sizeof(float) * (size_t)n);
  {
    GFX_OUTRO_INI();
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &fboAnt);
    glGetIntegerv(GL_VIEWPORT, vpAnt);
    glBindFramebuffer(GL_FRAMEBUFFER, ambFbo);
    telaW = AMB_W; telaH = AMB_H;
    glViewport(0, 0, AMB_W, AMB_H);
    glClearColor(NV_COR_FUNDO_R, NV_COR_FUNDO_G, NV_COR_FUNDO_B, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    gfx_rect(tela, 0, GFX_AMBIENTE, 0, 0, 0, 0, 1, 1, 1, nv_ambiente_forca);
    telaW = twAnt; telaH = thAnt;
    glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)fboAnt);
    glViewport(vpAnt[0], vpAnt[1], vpAnt[2], vpAnt[3]);
    GFX_OUTRO_FIM();
  }
}

void gfx_ambiente_preparar(void) {
  if (nv_ambiente_forca <= 0.003f || snapAtivo || !ambPreparar()) return;
  ambAssar();
}

void gfx_ambiente(float alfa) {
  float a = nv_ambiente_forca * alfa;
  GfxRect tela = { 0, 0, NV_TELA_W, NV_TELA_H };
  if (a <= 0.003f) return;
  // Inside a snapshot (another FBO active) or without FBO: the old path.
  if (snapAtivo || !ambPreparar() || ambChave[0] < 0.0f) {
    gfx_rect(tela, 0, GFX_AMBIENTE, 0, 0, 0, 0, 1, 1, 1, a);
    return;
  }
  // The bake lives in gfx_ambiente_preparar, BEFORE the screen clear: switching
  // target with the screen already cleared forces the tile-based GPU to write
  // and re-read the screen.
  // (Measured on the C9: that was not what cost — it was the blending, below —
  // but the right place to switch target is still before the clear.)
  gfx_tex_aspect_atual = 0.0f;
  // OPAQUE WITHOUT BLENDING when the caller is the clear in main.c (alpha 1):
  // the bake already carries the background underneath, so it REPLACES the
  // clear and the GPU does not need to read the screen to blend. MEASURED on
  // the C9: the same quad with blending cost enough to drop the idle home
  // from 60 to 48 fps.
  if (alfa >= 0.999f && gfx_opacidade_grupo >= 0.999f) {
    glDisable(GL_BLEND);
    gfx_rect(tela, ambTex, GFX_SNAP, 0, 0.0f, 1.0f, 0.0f, 0, 0, 0, 1.0f);
    glEnable(GL_BLEND);
  } else {
    gfx_rect(tela, ambTex, GFX_SNAP, 0, 0.0f, 1.0f, 0.0f, 0, 0, 0, alfa);
  }
}
void gfx_anel(GfxRect r, float raio, float esp,
              float cr, float cg, float cb, float ca) {
  if (r.h <= 0.0f || esp <= 0.0f) return;
  gfx_rect(r, 0, GFX_ANEL, 0, esp / r.h, 0, raio, cr, cg, cb, ca);
}
void gfx_anel_progresso(GfxRect r, float esp, float progresso,
                        float cr, float cg, float cb, float ca) {
  if (r.h <= 0.0f || esp <= 0.0f || progresso <= 0.0f) return;
  if (progresso >= 1.0f) {
    gfx_anel(r, 0.5f, esp, cr, cg, cb, ca);
    return;
  }
  gfx_rect(r, 0, GFX_ANEL, 0, esp / r.h, -progresso,
           0.5f, cr, cg, cb, ca);
}
// CONCENTRIC: the rect grows by g = gap + thickness on each side and the
// radius in pixels grows by the SAME g. With the normalized radius copied from
// the piece (the common mistake), the ring's corner ends up tighter than the
// piece's and the gap between the two fattens along the diagonal — or thins,
// when the piece is rounder than the ring.
void gfx_anel_fora(GfxRect peca, float raio, float folga, float esp,
                   float cr, float cg, float cb, float ca) {
  float g = folga + esp;
  GfxRect r = { peca.x - g, peca.y - g, peca.w + 2.0f * g, peca.h + 2.0f * g };
  if (peca.h <= 0.0f) return;
  gfx_anel(r, (raio * peca.h + g) / r.h, esp, cr, cg, cb, ca);
}
void gfx_cartao_foco_vidro(GfxRect r, float raio, float foco, float alfa,
                           float cr, float cg, float cb) {
  float f, luminancia, lavagem, baseR, baseG, baseB;
  GfxRect halo;
  if (r.w <= 0.0f || r.h <= 0.0f || alfa <= 0.001f) return;
  f = foco < 0.0f ? 0.0f : (foco > 1.0f ? 1.0f : foco);
  luminancia = cr * 0.2126f + cg * 0.7152f + cb * 0.0722f;
  lavagem = 0.29f * (1.0f - 0.48f * (luminancia > 0.65f ? (luminancia - 0.65f) / 0.35f : 0.0f));
  baseR = 0.057f + cr * 0.028f;
  baseG = 0.062f + cg * 0.028f;
  baseB = 0.078f + cb * 0.032f;
  if (f > 0.001f) {
    float folga = 0.38f;
    halo.x = r.x - r.h * folga;
    halo.y = r.y - r.h * folga;
    halo.w = r.w + r.h * folga * 2.0f;
    halo.h = r.h * (1.0f + folga * 2.0f);
    gfx_rect(halo, 0, GFX_SOMBRA, 1.0f, 0, 0, 0.5f,
             cr, cg, cb, 0.44f * f * alfa);
  }
  // The background lets the panel behind it show through; two light passes
  // create the color wash and the wide glass reflection without outline or
  // steps.
  gfx_cor(r, raio, baseR, baseG, baseB, alfa * (0.93f - 0.08f * f));
  if (f > 0.001f) {
    gfx_rect(r, 0, GFX_VEU_CARD, 0, 0, 0, raio,
             cr, cg, cb, lavagem * f * alfa);
    gfx_rect(r, 0, GFX_BRILHO_TOPO, 0, 0.38f, 0, raio,
             0.88f, 0.92f, 1.0f, 0.13f * f * alfa);
  }
}
void gfx_luz_canto(GfxRect r, float raio, float cx, float cy, float alcance,
                   float cr, float cg, float cb, float ca) {
  if (r.w <= 0.0f || r.h <= 0.0f || ca <= 0.001f) return;
  gfx_rect(r, 0, GFX_LUZ, alcance / r.h, cx / r.w, cy / r.h, raio, cr, cg, cb, ca);
}
// Transparent hole through which the device's video plane shows.
//
// It must be with blend OFF. With blend on, writing alpha 0 merely mixes with
// what is already in the destination and the final alpha stays 1 — the
// surface remains opaque and the video stays invisible, with no error at all.
// And the alpha here is the window's compositing channel, so this only has
// effect with SDL_GL_ALPHA_SIZE 8 requested before creating the window.
void gfx_furo(GfxRect r) {
  gfx_furo_raio(r, 0.0f);
}

void gfx_furo_raio(GfxRect r, float raio) {
  glDisable(GL_BLEND);
  gfx_rect(r, 0, GFX_COR, 0, 0, 0, raio, 0, 0, 0, 0);
  glEnable(GL_BLEND);
}

// MULTIPLY what is already drawn in `r` by `k` (0..1), colour only: with
// GL_ZERO/GL_SRC_COLOR the destination becomes dst * (k,k,k,1), so the alpha
// the TV composites with (the video hole, the veils) is untouched and only the
// graphics get darker. Used to dim the player's controls on HDR video.
void gfx_multiplicar(GfxRect r, float k) {
  if (k >= 0.999f) return;
  if (k < 0.0f) k = 0.0f;
  glBlendFunc(GL_ZERO, GL_SRC_COLOR);
  gfx_rect(r, 0, GFX_COR, 0, 0, 0, 0.0f, k, k, k, 1.0f);
  glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
}

void gfx_esqueleto(GfxRect r, float raio, float cr, float cg, float cb, float ca) {
  // With reduced animations, the static surface: it is the same "loading" with
  // nothing passing over it.
  if (anim_politica_reduzida) { gfx_cor(r, raio, cr, cg, cb, ca); return; }
  // 1.8 s cycle: 1.35 s crossing (from -0.25 to 1.35 of the screen) and the rest
  // with the wave offscreen, so the screen breathes between one pass and the
  // next.
  Uint32 ms = SDL_GetTicks() % 1800u;
  float onda = -0.25f + 1.60f * ((float)ms / 1350.0f);
  gfx_rect(r, 0, GFX_ESQUELETO, r.w / NV_TELA_W, onda, r.x / NV_TELA_W, raio,
           cr, cg, cb, ca);
}

void gfx_textura(GfxRect r, GLuint tex) {
  gfx_rect(r, tex, GFX_CARD, 0, 0, 0, 0.0f, 0, 0, 0, 1);
}

int gfx_snap_iniciar(int w, int h) {
  snapW = w; snapH = h;
  glGenTextures(1, &snapTex);
  glBindTexture(GL_TEXTURE_2D, snapTex);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, w, h, 0, GL_RGB, GL_UNSIGNED_BYTE, NULL);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  gfx_tex_esquecer(0);  // the bind above was outside gfx_rect
  glGenFramebuffers(1, &snapFbo);
  glBindFramebuffer(GL_FRAMEBUFFER, snapFbo);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, snapTex, 0);
  GLenum st = glCheckFramebufferStatus(GL_FRAMEBUFFER);
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  if (st != GL_FRAMEBUFFER_COMPLETE) {
    printf("snapshot indisponivel (fbo 0x%x) — seguindo sem ele\n", st);
    glDeleteFramebuffers(1, &snapFbo); glDeleteTextures(1, &snapTex);
    snapFbo = snapTex = 0;
    return 0;
  }
  return 1;
}

int gfx_snap_ok(void) { return snapFbo != 0; }
unsigned int gfx_snap_textura(void) { return snapTex; }

void gfx_snap_comecar(void) {
  if (!snapFbo || snapAtivo) return;
  GFX_OUTRO_INI();
  snapTelaW = telaW; snapTelaH = telaH;
  telaW = snapW; telaH = snapH;
  snapAtivo = 1;
  glGetIntegerv(GL_FRAMEBUFFER_BINDING, &snapFboAnt);
  glGetIntegerv(GL_VIEWPORT, snapVpAnt);
  glBindFramebuffer(GL_FRAMEBUFFER, snapFbo);
  // uTela stays in full-screen coordinates: the smaller viewport does the
  // downscale by itself, and no layout code needs to know an FBO exists.
  glViewport(0, 0, snapW, snapH);
  GFX_OUTRO_FIM();
}

void gfx_snap_terminar(void) {
  if (!snapFbo || !snapAtivo) return;
  GFX_OUTRO_INI();
  telaW = snapTelaW; telaH = snapTelaH;
  snapAtivo = 0;
  glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)snapFboAnt);
  glViewport(snapVpAnt[0], snapVpAnt[1], snapVpAnt[2], snapVpAnt[3]);
  GFX_OUTRO_FIM();
}

void gfx_snap_desenhar(void) {
  if (!snapTex) return;
  GfxRect r = { 0, 0, NV_TELA_W, NV_TELA_H };
  gfx_tex_aspect_atual = 0.0f;
  gfx_rect(r, snapTex, GFX_SNAP, 0, 0.0f, 1.0f, 0.0f, 0, 0, 0, 1.0f);
}

void gfx_snap_desenhar_alfa(float alfa) {
  if (!snapTex || alfa <= 0.0f) return;
  GfxRect r = { 0, 0, NV_TELA_W, NV_TELA_H };
  gfx_tex_aspect_atual = 0.0f;
  gfx_rect(r, snapTex, GFX_SNAP, 0, 0.0f, 1.0f, 0.0f, 0, 0, 0,
           alfa > 1.0f ? 1.0f : alfa);
}

void gfx_snap_encerrar(void) {
  if (snapFbo) glDeleteFramebuffers(1, &snapFbo);
  if (snapTex) glDeleteTextures(1, &snapTex);
  snapFbo = snapTex = 0;
}

// --- icones ------------------------------------------------------------------
static char dirIcones[512];

void gfx_icones_dir(const char *dirArte) {
  snprintf(dirIcones, sizeof dirIcones, "%s/icones", dirArte ? dirArte : ".");
}

void gfx_icone(GfxRect r, const char *nome, float cr, float cg, float cb, float ca) {
  char cam[600];
  GLuint t;
  if (!nome || !nome[0] || !dirIcones[0]) return;
  // ABSOLUTE path: the app's working directory is not the art folder, and
  // with a relative path IMG_Load fails silently and the icon disappears with
  // no error. Same trap already documented in extras_caminho_marca.
  snprintf(cam, sizeof cam, "%s/%s.png", dirIcones, nome);
  // Ask by the drawing width: a 38px icon does not need the file's 128, and the
  // per-use ceiling is what keeps the cache out of the red.
  t = tex_obter_larg(cam, r.w);
  if (!t) return;
  gfx_tex_aspect_atual = 0.0f;   // the file is already square
  gfx_rect(r, t, GFX_MARCA, 0, 0, 0, 0.0f, cr, cg, cb, ca);
}

void gfx_recorte(float x, float y, float w, float h) {
  GFX_OUTRO_INI();
  if (w <= 0.0f || h <= 0.0f) { glEnable(GL_SCISSOR_TEST); glScissor(0, 0, 0, 0);
                                GFX_OUTRO_FIM(); return; }
  // Two conversions happen here, and nowhere else in the app:
  //
  // 1. glScissor counts from the BOTTOM-left corner; the rest works with y
  //    growing downward.
  // 2. glScissor speaks in BUFFER PIXELS, not layout coordinates. On a retina
  //    screen the buffer is twice the size, and without the scale the clip
  //    covered a quarter of the requested area — the side menu lost its first
  //    two items and the labels came out cut in the middle of the word.
  float ex = (float)telaW / NV_TELA_W, ey = (float)telaH / NV_TELA_H;
  int yy = (int)((NV_TELA_H - (y + h)) * ey);
  glEnable(GL_SCISSOR_TEST);
  glScissor((int)(x * ex), yy, (int)(w * ex), (int)(h * ey));
  GFX_OUTRO_FIM();
}
void gfx_sem_recorte(void) { glDisable(GL_SCISSOR_TEST); }

// Vidro da barra. A copia tem somente 1120x128 unidades de layout; o filtro
// trabalha em 280x32. A largura animada da capsula nunca realoca texturas.
#define VIDRO_X 400.0f
#define VIDRO_W 1120.0f
#define VIDRO_H 128.0f
#define VIDRO_BW 280
#define VIDRO_BH 32
static GLuint vidroCopia, vidroTex[2], vidroFbo[2];
static int vidroCopiaW, vidroCopiaH, vidroPronto, vidroFalhou;

static void vidroTopoEncerrar(void) {
  if (vidroCopia) {
    gfx_tex_esquecer(vidroCopia);
    glDeleteTextures(1, &vidroCopia);
    vidroCopia = 0;
  }
  for (int i = 0; i < 2; i++) {
    if (vidroFbo[i]) glDeleteFramebuffers(1, &vidroFbo[i]);
    if (vidroTex[i]) {
      gfx_tex_esquecer(vidroTex[i]);
      glDeleteTextures(1, &vidroTex[i]);
    }
    vidroFbo[i] = vidroTex[i] = 0;
  }
  vidroCopiaW = vidroCopiaH = vidroPronto = vidroFalhou = 0;
}

static GLuint vidroTextura(int w, int h) {
  GLuint tex;
  glGenTextures(1, &tex);
  glBindTexture(GL_TEXTURE_2D, tex);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA,
               GL_UNSIGNED_BYTE, NULL);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  gfx_tex_esquecer(0);
  return tex;
}

void gfx_vidro_topo_capturar(void) {
  GLint fbo, vp[4];
  GLboolean mistura = glIsEnabled(GL_BLEND), tesoura = glIsEnabled(GL_SCISSOR_TEST);
  vidroPronto = 0;
  if (vidroFalhou) return;
  glGetIntegerv(GL_FRAMEBUFFER_BINDING, &fbo);
  glGetIntegerv(GL_VIEWPORT, vp);
  if (vp[2] <= 0 || vp[3] <= 0) return;
  int x = (int)floorf(VIDRO_X * vp[2] / NV_TELA_W);
  int w = (int)ceilf((VIDRO_X + VIDRO_W) * vp[2] / NV_TELA_W) - x;
  int h = (int)ceilf(VIDRO_H * vp[3] / NV_TELA_H);
  glActiveTexture(GL_TEXTURE0);
  if (vidroCopia && (w != vidroCopiaW || h != vidroCopiaH))
    vidroTopoEncerrar();
  if (!vidroCopia) {
    vidroCopia = vidroTextura(w, h);
    vidroCopiaW = w; vidroCopiaH = h;
    for (int i = 0; i < 2; i++) {
      vidroTex[i] = vidroTextura(VIDRO_BW, VIDRO_BH);
      glGenFramebuffers(1, &vidroFbo[i]);
      glBindFramebuffer(GL_FRAMEBUFFER, vidroFbo[i]);
      glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
                             GL_TEXTURE_2D, vidroTex[i], 0);
      if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
        vidroTopoEncerrar();
        vidroFalhou = 1;
        glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)fbo);
        return;
      }
    }
    glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)fbo);
  }
  GFX_OUTRO_INI();
  glBindTexture(GL_TEXTURE_2D, vidroCopia);
  glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0,
                     vp[0] + x, vp[1] + vp[3] - h, w, h);
  gfx_tex_esquecer(0);
  glDisable(GL_SCISSOR_TEST);
  glDisable(GL_BLEND);
  glViewport(0, 0, VIDRO_BW, VIDRO_BH);
  GfxRect cheio = {0, 0, NV_TELA_W, NV_TELA_H};
  // As duas passadas invertem y duas vezes; a copia conserva a orientacao
  // do framebuffer, tratada explicitamente pelo shader de composicao.
  glBindFramebuffer(GL_FRAMEBUFFER, vidroFbo[0]);
  gfx_rect(cheio, vidroCopia, GFX_BLUR, 0, 1.35f / VIDRO_BW, 0,
            0, 0, 0, 0, 1);
  glBindFramebuffer(GL_FRAMEBUFFER, vidroFbo[1]);
  gfx_rect(cheio, vidroTex[0], GFX_BLUR, 0, 0, 1.35f / VIDRO_BH,
            0, 0, 0, 0, 1);
  glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)fbo);
  glViewport(vp[0], vp[1], vp[2], vp[3]);
  if (mistura) glEnable(GL_BLEND);
  if (tesoura) glEnable(GL_SCISSOR_TEST);
  vidroPronto = 1;
  GFX_OUTRO_FIM();
}

void gfx_vidro_topo_desenhar(GfxRect r, float raio) {
  if (!vidroPronto || r.x < VIDRO_X || r.x + r.w > VIDRO_X + VIDRO_W ||
      r.y < 0 || r.y + r.h > VIDRO_H) {
    gfx_cor(r, raio, .105f, .108f, .120f, .72f);
    return;
  }
  float varreAnt = gfx_varre_atual;
  gfx_varre_atual = r.h / VIDRO_H;
  gfx_rect(r, vidroTex[1], GFX_VIDRO_TOPO, r.w / VIDRO_W,
            (r.x - VIDRO_X) / VIDRO_W, r.y / VIDRO_H,
            raio, 0, 0, 0, 1);
  gfx_varre_atual = varreAnt;
}

static int criaAlvo(int i, int w, int h) {
  glGenTextures(1, &borTex[i]);
  glBindTexture(GL_TEXTURE_2D, borTex[i]);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, w, h, 0, GL_RGB, GL_UNSIGNED_BYTE, NULL);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  gfx_tex_esquecer(0);  // the bind above was outside gfx_rect
  glGenFramebuffers(1, &borFbo[i]);
  glBindFramebuffer(GL_FRAMEBUFFER, borFbo[i]);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, borTex[i], 0);
  GLenum st = glCheckFramebufferStatus(GL_FRAMEBUFFER);
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  return st == GL_FRAMEBUFFER_COMPLETE;
}

int gfx_borrao_iniciar(int w, int h) {
  borW = w; borH = h;
  // 0/1 = detail, 2/3 = home, 4/5 = background of the Settings modals.
  if (!criaAlvo(0, w, h) || !criaAlvo(1, w, h) ||
      !criaAlvo(2, w, h) || !criaAlvo(3, w, h) ||
      !criaAlvo(4, w, h) || !criaAlvo(5, w, h)) {
    gfx_borrao_encerrar();
    printf("desfoque indisponivel: seguindo sem ele\n");
    return 0;
  }
  return 1;
}
int gfx_borrao_disponivel(int via) {
  return via >= 0 && via < 3 && borFbo[via * 2] && borTex[via * 2];
}

// Draws the art on the target and runs the gaussian twice. Only runs when the
// art changes — the result is kept in the texture.
void gfx_borrao_gerar(int via, unsigned int tex, float texAspecto) {
  int a0 = via * 2, a1 = a0 + 1;
  if (via < 0 || via >= 3) return;
  if (!borFbo[a0] || !tex) return;
  GfxRect cheio = { 0, 0, NV_TELA_W, NV_TELA_H };
  GFX_OUTRO_INI();
  glDisable(GL_BLEND);
  glViewport(0, 0, borW, borH);

  glBindFramebuffer(GL_FRAMEBUFFER, borFbo[a0]);
  gfx_tex_aspect_atual = texAspecto;
  // Path 2 reads the capture from an FBO, whose texture has the opposite vertical origin.
  gfx_rect(cheio, tex, GFX_SNAP, 0, 0, via == 2 ? 1.0f : 0.0f,
           0.0f, 0, 0, 0, 1.0f);
  gfx_tex_aspect_atual = 0.0f;

  // The step is larger than a texel: with a one-texel step the blur barely
  // covers 4px of the target, which stretched 4x still leaves the image
  // structure visible. On background art, the strong blur hides the details.
  // Behind modals, it must keep the screen recognizable even after the 480x270
  // target is enlarged.
  float passo = via == 2 ? 1.2f : NV_BLUR_PASSO;
  float px = passo / (float)borW, py = passo / (float)borH;
  glBindFramebuffer(GL_FRAMEBUFFER, borFbo[a1]);
  gfx_rect(cheio, borTex[a0], GFX_BLUR, 0, px, 0.0f, 0.0f, 0, 0, 0, 1.0f);
  glBindFramebuffer(GL_FRAMEBUFFER, borFbo[a0]);
  gfx_rect(cheio, borTex[a1], GFX_BLUR, 0, 0.0f, py, 0.0f, 0, 0, 0, 1.0f);

  glEnable(GL_BLEND);
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  glViewport(0, 0, telaW, telaH);
  GFX_OUTRO_FIM();
}

void gfx_borrao_desenhar(int via, GfxRect r, float alpha) {
  int a0 = via * 2;
  if (via < 0 || via >= 3) return;
  if (!borTex[a0]) return;
  gfx_tex_aspect_atual = 0.0f;
  if (via == 2)
    // Modal background: the whole screen, without the art fade used by the Home.
    gfx_rect(r, borTex[a0], GFX_SNAP, 0, 0, 1.0f, 0.0f, 0, 0, 0, alpha);
  else
    gfx_rect(r, borTex[a0], GFX_FUNDO, 0, 0, 0, 0.0f, 0, 0, 0, alpha);
}

void gfx_borrao_encerrar(void) {
  for (int i = 0; i < 6; i++) {
    if (borFbo[i]) { glDeleteFramebuffers(1, &borFbo[i]); borFbo[i] = 0; }
    if (borTex[i]) { glDeleteTextures(1, &borTex[i]); borTex[i] = 0; }
  }
}

// --- BLURRED THUMBNAIL (blurUnwatchedEpisodes, #133) -------------------------
//
// The "Desfocar nao assistidos" (blur unwatched) setting was read from the
// account and from the Settings screen and WAS NOT USED ANYWHERE:
// ajustes_desfocar_nao_assistidos() had only one caller, the account test. On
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
// NV_DESF_POR_QUADRO per frame.
#define NV_DESF_W 96
#define NV_DESF_H 54
#define NV_DESF_N 16            // visible cards + margin for scrolling
#define NV_DESF_POR_QUADRO 2
// Gaussian step in target texels. With 9 samples the blur reaches
// +-4 steps: 1.6 * 4 / 96 = ~6.7% of the width on each side, ~43 px on a 640
// card. The still's face and text vanish; the color and composition remain.
#define NV_DESF_PASSO 1.6f

typedef struct { GLuint src, tex; unsigned long chave, uso; } Desf;
static Desf desf[NV_DESF_N];
static GLuint desfFbo = 0, desfTmp = 0;
static int desfFalhou = 0;
static unsigned long desfRelogio = 0;

static unsigned long desfHash(const char *s) {
  unsigned long h = 5381;
  if (s) while (*s) h = h * 33u + (unsigned char)*s++;
  return h;
}

static void desfEsquecerFonte(GLuint tex) {
  for (int i = 0; i < NV_DESF_N; i++)
    if (desf[i].src == tex) { desf[i].src = 0; desf[i].chave = 0; }
}

static GLuint desfNovaTex(void) {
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
  gfx_tex_esquecer(0);  // the bind above was outside gfx_rect
  return t;
}

static int desfPreparar(void) {
  GLenum st;
  if (desfFbo) return 1;
  if (desfFalhou) return 0;
  desfTmp = desfNovaTex();
  glGenFramebuffers(1, &desfFbo);
  glBindFramebuffer(GL_FRAMEBUFFER, desfFbo);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, desfTmp, 0);
  st = glCheckFramebufferStatus(GL_FRAMEBUFFER);
  if (st != GL_FRAMEBUFFER_COMPLETE) {
    printf("[desfoque] alvo da miniatura incompleto (0x%x): cards sem desfoque\n",
           (unsigned)st);
    fflush(stdout);
    desfFalhou = 1;
    desfEncerrar();
    return 0;
  }
  return 1;
}

GLuint gfx_desfocado(GLuint src, const char *chave) {
  unsigned long h = desfHash(chave);
  int i, vago = -1;
  if (!src) return 0;
  desfRelogio++;
  for (i = 0; i < NV_DESF_N; i++)
    if (desf[i].tex && desf[i].src == src && desf[i].chave == h) {
      desf[i].uso = desfRelogio;
      return desf[i].tex;
    }
  if (desfGeradosQuadro >= NV_DESF_POR_QUADRO) return 0;
  // Free slot: first one without a source, otherwise the least recently used.
  for (i = 0; i < NV_DESF_N; i++)
    if (!desf[i].src) { vago = i; break; }
  if (vago < 0) {
    vago = 0;
    for (i = 1; i < NV_DESF_N; i++)
      if (desf[i].uso < desf[vago].uso) vago = i;
  }
  {
    GLint fboAnt = 0, vp[4];
    GLboolean tesoura = glIsEnabled(GL_SCISSOR_TEST);
    GLboolean mistura = glIsEnabled(GL_BLEND);
    GLuint dst;
    float aspAnt = gfx_tex_aspect_atual;
    GfxRect cheio = { 0, 0, NV_TELA_W, NV_TELA_H };
    // State read from GL on purpose, and only here: the card may be being
    // drawn inside the home snapshot or under gfx_recorte, and blindly going
    // back to framebuffer 0 with the screen viewport would break both.
    // Costs one glGet per NEW thumbnail, not per frame.
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &fboAnt);
    glGetIntegerv(GL_VIEWPORT, vp);
    if (!desfPreparar()) { glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)fboAnt); return 0; }
    if (!desf[vago].tex) desf[vago].tex = desfNovaTex();
    dst = desf[vago].tex;
    GFX_OUTRO_INI();
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_BLEND);
    glViewport(0, 0, NV_DESF_W, NV_DESF_H);
    gfx_tex_aspect_atual = 0.0f;   // the WHOLE art, stretched; the card crops afterward
    // Pass 1: horizontal, reading the original art and already reducing. Writing
    // to an FBO flips the y axis (see GFX_SNAP); pass 2 flips it again, and
    // the result comes out upright for GFX_CARD, like ordinary art.
    glBindFramebuffer(GL_FRAMEBUFFER, desfFbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, desfTmp, 0);
    gfx_rect(cheio, src, GFX_BLUR, 0, NV_DESF_PASSO / (float)NV_DESF_W, 0.0f,
             0.0f, 0, 0, 0, 1.0f);
    // Pass 2: vertical, from the intermediate to the stored texture.
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, dst, 0);
    gfx_rect(cheio, desfTmp, GFX_BLUR, 0, 0.0f, NV_DESF_PASSO / (float)NV_DESF_H,
             0.0f, 0, 0, 0, 1.0f);
    gfx_tex_aspect_atual = aspAnt;
    glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)fboAnt);
    glViewport(vp[0], vp[1], vp[2], vp[3]);
    if (mistura) glEnable(GL_BLEND);
    if (tesoura) glEnable(GL_SCISSOR_TEST);
    GFX_OUTRO_FIM();
  }
  desf[vago].src = src;
  desf[vago].chave = h;
  desf[vago].uso = desfRelogio;
  desfGeradosQuadro++;
  return desf[vago].tex;
}

static void desfEncerrar(void) {
  for (int i = 0; i < NV_DESF_N; i++) {
    if (desf[i].tex) { gfx_tex_esquecer(desf[i].tex); glDeleteTextures(1, &desf[i].tex); }
    desf[i].tex = desf[i].src = 0; desf[i].chave = desf[i].uso = 0;
  }
  if (desfFbo) { glDeleteFramebuffers(1, &desfFbo); desfFbo = 0; }
  if (desfTmp) { gfx_tex_esquecer(desfTmp); glDeleteTextures(1, &desfTmp); desfTmp = 0; }
}
