// Drawing layer: a single shader with a rounded-rectangle SDF, able to
// draw a card with texture, diffuse shadow, color rectangle and the hero with
// gradient. A single GL program avoids state switching on every primitive,
// which is what costs the most on this GPU.
#ifndef NV_GFX_H
#define NV_GFX_H
#include "gl_compat.h"

typedef enum {
  GFX_CARD   = 0,  // texture with corners, parallax and specular
  GFX_SHADOW = 1,  // mancha difusa (cor de uCor; `foco` = intensidade)
  GFX_COLOR    = 2,  // retangulo/pill de cor solida
  GFX_HERO   = 3,  // art with gradient for the background (accepts alpha for crossfade)
  GFX_VEIL    = 4,  // dark veil at the base of the card, under overlaid text
  GFX_TEXT  = 5,  // glyph: the shape comes from the texture alpha, not the RGB
  GFX_BG  = 6,  // arte desfocada por mipmap; `foco` carrega o bias
  GFX_VEIL_TOP = 7,// dark gradient from top to bottom (header bar)
  GFX_SNAP   = 8,  // ready-made image: no SDF, no effect, just the quad
  GFX_PLAY   = 9,  // "play" triangle, pointing right
  GFX_BLUR   = 10, // one gaussian blur pass; uPar gives the direction
  // DETAIL screen background: the art in "cover" already merged with the web
  // app's horizontal vignette. A single mode, and not art + veil on top,
  // because those are two FULL-screen layers — on this GPU the cost is fill,
  // and the second pass alone dropped the frame rate.
  GFX_DETAIL = 11,
  // Full-screen hero. Same idea as GFX_HERO, with the ramps of the OTHER state
  // of the preference: they cover more of the screen and are deeper. Two modes
  // and not one parameterized because the stops are annotated alongside the
  // measurements, and that is how this shader has been maintained.
  // pary = 1 picks the 2.0 ramps: the picture is behind the whole screen, with
  // the text on the left and one row at the bottom.
  GFX_HERO_FULL = 12,
  // Hollow outline, solid or dashed. Uses the same SDF as the other modes —
  // the stroke is `-thickness < d < 0`, INSIDE the rect —, so it works for
  // rounded rectangles as well as for circles (radius 0.5 = circle).
  // Prefer gfx_ring / gfx_ring_outside, which take the thickness in pixels.
  //
  // Pass the thickness in `parx`, in the same normalized scale as `raio`, and
  // the number of dashes of the dotted pattern in `pary` (0 = continuous
  // ring). Example, the dashed circle for "unwatched episode":
  //
  //   gfx_rect(r, 0, GFX_RING, 0, 0.06f, 12.0f, 0.5f, 1,1,1, 0.55f);
  //
  // Do not paint the center with the background color to fake a ring: where
  // the veil is at 0.06 the background shows through it and the plug looks
  // like a light smudge.
  GFX_RING = 13,
  // Icons of the round buttons on the title screen. They exist as SDF for the
  // same reason as GFX_PLAY: the glyphs are SVG on the web and the embedded
  // family does not guarantee any symbol. Before, the three buttons were "+"
  // and two "...", which do not say what they do.
  //
  // GFX_EYE — "mark as watched". Lens (two arcs), solid iris and, with
  // `parx > 0.5`, the diagonal slash of the "unwatched" state.
  GFX_EYE = 14,
  // GFX_SOURCES — three stacked bars, the "source list" symbol. It took the
  // place of the YouTube glyph: this app does not play YouTube trailers (there
  // is no stream extractor), and a button that promises what it does not do is
  // worse than a button with another function. Sources are something the app
  // KNOWS how to do.
  GFX_SOURCES = 15,
  // GFX_BRAND — ONE-COLOR logo: the shape comes from the texture's ALPHA and
  // the color comes from uCor. It is the opposite of GFX_TEXT, which
  // preserves the texture's RGB.
  //
  // It exists for the title logo. TMDB serves light and dark logos without
  // marking which is which, and a black logo over a dark backdrop vanishes.
  // Tinting through GFX_TEXT does not work: there the texture RGB passes
  // straight through, and it HAS to — otherwise the IMDb logo becomes a white
  // silhouette and all colored text on the screen loses its color, which
  // already comes baked in by SDL_ttf.
  //
  // Use ONLY with one-color art. A colored logo (the gold, the red) goes
  // through GFX_CARD, otherwise it becomes a flat smudge.
  GFX_BRAND = 16,
  // GFX_VEIL_LOW — PURELY VERTICAL gradient, transparent at the top and opaque
  // at the base. It is the pair of GFX_VEIL_TOP.
  //
  // THE BASE COLOR IS THE ONE YOU PASS (uCor.rgb). To darken, pass 0,0,0.
  // To ERASE an art against the page background, pass the background color
  // and alpha 1: converging to black where the page is #0D0D0D leaves a
  // straight seam at the height where the art ends.
  //
  // The player used GFX_VEIL here, which darkens the base AND THE LEFT. That
  // veil was made for the home hero, where the text sits in the bottom-left
  // corner; in the player the lateral component left the rectangle's top-left
  // corner dark while the right one was transparent, and the edge between the
  // two read like a slab — the "straight rectangle" the owner pointed out.
  //
  // The curve is the smoothstep RAISED TO THE SQUARE: a plain smoothstep
  // still leaves a noticeable band where the ramp starts, because the eye
  // sees the second derivative. Squared, the start is nearly flat and the
  // transition vanishes.
  GFX_VEIL_LOW = 17,
  GFX_SOCIAL = 18, // static wine/coral ambient background, no texture or blur
  // Circular photo without the card SDF. The disc has its own radial mask,
  // so the edge is uniform and burr-free at any size.
  GFX_AVATAR = 19,
  // Editorial portrait: clean photo anchored to the right, desaturated and
  // dissolved into the background. Made for people, not for 16:9 backdrops
  // with embedded text.
  GFX_PORTRAIT = 20,
  // Solid geometric disc. Used as the base of the avatar and of the focus so
  // the outline is always concentric, instead of being painted over the photo.
  GFX_DISK = 21,
  GFX_EDITORIAL = 22, // unmodified cinematic art, edge fade only; caller fits aspect
  // GFX_VEIL_CARD — the episode card's veil, with the ramp EVALUATED PER PIXEL
  // and respecting the rounded corners.
  //
  // It used to be 14 stacked rectangles, one per ramp step. On a 55" TV that
  // is visible: the owner sent the card photo with the bands counted by eye,
  // "you can see the gradient steps". Raising the number of steps does not
  // help — the eye sees the SECOND derivative, and the seam between bands
  // keeps showing (it is the same reason GFX_VEIL_LOW squares the
  // smoothstep). Each band was also a full-width quad with SDF, so that was
  // 14 fill passes per card.
  //
  // The ramp is the SAME as before, the one from the web app's
  // `linear-gradient`: alpha 0.06 at the top, 0.18 at 22%, 0.62 at 52%, 0.86
  // at 82% and 0.95 at the base — only now interpolated in the fragment.
  GFX_VEIL_CARD = 23,
  // GFX_GLOW_TOP — LIGHT highlight at the top of the card, with the ramp per
  // pixel and respecting the rounded corners. It is the light pair of
  // GFX_VEIL_CARD.
  //
  // It exists because the "depth effect" (cardDepth* from the web) was drawn
  // with TWO FLAT RECTANGLES: a 12 to 30 px white one at the top and another
  // covering 28% of the height. The owner described the result as "a thick
  // bar at the top, it looks odd", and that was literally it — even passing
  // over the rounded corners, because gfx_color with its own radius does not
  // follow the card corner underneath.
  //
  // uPar.x = how far the ramp goes, as a fraction of THIS rectangle's HEIGHT.
  // The color comes from uCor.rgb (white for highlight), the alpha from uCor.a.
  GFX_GLOW_TOP = 24,
  // GFX_ART — the image as it is, only with ROUNDED CORNERS.
  //
  // It exists because of the channel logo that comes with its own background
  // (HBO Max's black square, Disney+'s gray): it was drawn by GFX_TEXT,
  // which has no SDF at all, so the file's square showed with a sharp corner
  // inside a rounded card — that is what the owner saw.
  //
  // None of the modes that already had SDF would do: GFX_CARD darkens the art
  // by 20% when `foco` is 0 and also crops 3% off each edge for the parallax
  // (over-scan), which on a logo eats the margin the file itself reserves;
  // GFX_BRAND throws away the RGB and paints one color. Here the RGB and the
  // alpha go in whole, multiplied only by the SDF mask.
  GFX_ART = 25,
  // GFX_LIGHT — diffuse light INSIDE a rounded rectangle: the radial falloff
  // of GFX_SHADOW, only clipped by the panel corners (uRaio) instead of by
  // the scissor. It exists for the "light entering through the corner" of the
  // floating panels (menu.c, 21/09/2026): with gfx_crop the stain painted
  // the corner outside the rounding and the card came out with a SQUARE
  // corner — that is what the reminder card's capture showed. Here a single
  // draw the size of the panel does both, and still costs less fill than a
  // stain 1.3x the width under the scissor.
  //
  //   uPar.xy = center of the light, as a fraction of the rectangle (may be outside it)
  //   uFoco   = reach of the light, as a fraction of the rectangle's HEIGHT
  //   uCor    = color and alpha at the center; smooth falloff uses highp when
  //             available and cubic smoothstep raised to the square to open
  //             up the penumbra.
  //
  // Use gfx_light_corner, which does this math in pixels.
  GFX_LIGHT = 26,
  // GFX_BELL — vector glyph of the notices toast. The toast appears before the
  // texture cache has necessarily finished loading, so the bell cannot depend
  // on an asynchronous PNG to exist on the first frame.
  GFX_BELL = 27,
  // GFX_SKELETON — LOADING card surface with a band of light that crosses the
  // screen (skeleton shimmer). Use gfx_skeleton, which computes the wave and
  // falls back to static GFX_COLOR with reduced animations.
  GFX_SKELETON = 28,
  // GFX_LINE — straight line segment with core and halo, resolved in the
  // fragment shader. It exists for the Explore screen's constellation: there
  // was no line primitive (only aligned rectangles), and dotting with dozens
  // of discs cost one draw per dot. The segment goes from one corner to the
  // opposite of the rectangle, discounting the halo margin:
  //   uPar.x = 0 -> from top-left to bottom-right; 1 -> bottom-left to top-right
  //   uFoco  = half thickness of the core, as a fraction of the rectangle's HEIGHT
  //   uRaio  = reach of the halo (and margin), in the same unit
  // The rectangle is the segment's envelope: the caller splits long lines into
  // pieces so the envelope does not become a full-screen area (see explore.c).
  GFX_LINE = 29,
  // GFX_SKY — Explore's procedural sky in one pass: dark base, nebula tinted by
  // uCor and stars per grid cell with twinkle.
  //   uPar  = grid drift (parallax), in cells
  //   uFoco = time in seconds (0 = still, for reduced animations)
  // It replaces the screen's background fill, so it adds no full layer.
  GFX_SKY = 30,
  // LIVE COLOR (live_color.h). The first two are NOT requested by name: gfx_rect
  // swaps GFX_COLOR and GFX_RING for them when the color passed is exactly the
  // live highlight and the theme is "Dinâmica gradiente" or "imersiva" — and
  // that is how the button, the focused row and the ring in ~40 files become
  // a gradient without any of them changing. The stops come from nv_grad_live,
  // and the light moves slowly with nv_time_live (the gradient "breathes";
  // static with reduced animations).
  GFX_COLOR_GRAD = 31,
  GFX_RING_GRAD = 32,
  // GFX_AMBIENT — the art's color LEAKING into the interface: four large, soft
  // lights (left, right, top, bottom) with the art's region colors, in a
  // single full-screen pass, with dither against banding. Use gfx_ambient.
  GFX_AMBIENT = 33,
  GFX_GLASS_TOP = 34, // captura desfocada sob a capsula de navegacao
  // THE ECLIPSE (eyes.h): the Roroflix eye, the bright bead that is a clock's hand,
  // and the same light coming from behind a card. Called through the three
  // functions gfx_eclipse_* below.
  GFX_ECLIPSE = 35,
  GFX_ECLIPSE_BEAD = 36,
  GFX_ECLIPSE_EDGE = 37,
  // THE PLAYER'S CONTROLS (deck.h), drawn with gfx_light_current:
  // the shade over the film (uFoco = its share of the screen's height, parx 0..1 from
  // the controls to an open row, pary 1 = the pause screen's, from the left),
  GFX_FILM_VEIL = 38,
  // the bar made of the film's colors (a texture 3 pixels high: top, middle and
  // bottom of each moment; uFoco = how much has been played),
  GFX_FILM_BAR = 39,
  // the eye on the bar (parx = where it looks, -1..1; uFoco 1 = an eye, 0 = a dot)
  GFX_FILM_EYE = 40,
  // and the ring of light of the pause screen (uFoco = how far round it goes).
  GFX_FILM_RING = 41,
  // A TITLE'S PICTURE IN A PIECE THAT CHANGES SIZE (island.c, alerts.c): cover, with
  // rounded corners, and the crop leans to the upper part, where the faces are.
  // parx > 0: it dissolves to the right, gone at that share of the width.
  // uFoco 0..1: a shade of uCor.rgb from the bottom, for the words on it.
  GFX_PICTURE = 42,
  GFX_NMODES = 43
} GfxMode;

typedef struct {
  float x, y, w, h;
} GfxRect;

// Aspect ratio (w/h) of the texture to draw. 0 = map directly (text, veil).
// Set BEFORE gfx_rect so the art is cropped, never stretched.
extern float gfx_tex_aspect_current;
// 1 = GFX_CARD must always fill the frame with cover. Used by the editorial
// 4:3 shape, which cannot fall back to contain when it receives 16:9 art.
extern float gfx_card_force_cover_current;
// 1 = the focused poster gets the light rim in GFX_CARD; 0 = it does not. It
// is a user setting (Settings > Foco no cartaz), read once per frame by the
// screen that draws; the focus glow and specular do not depend on it.
extern float gfx_border_focus_current;
// Offset of the focus light in GFX_CARD (reveal.h, reveal_sweep): 0 = specular
// band at rest. Whoever sets it for a card puts it back to 0 right after.
extern float gfx_sweep_current;
// LIVING ARTWORK: {pan x, pan y, shrink} of the texture window in the modes
// that crop with cover(). {0,0,0} = still. Whoever draws a full-screen backdrop
// calls gfx_drift(settings_art_drift()) before and gfx_drift(0) right after.
extern float gfx_drift_current[3];
void gfx_drift(int on);
// THE BIG PICTURE ON ITS WAY (art_stack.h), for GFX_HERO_FULL: {x, y, edge}. How far it
// still is from its place, in screens, and how soft its leading edge is. {0,0,0} = there.
// With no edge it is the picture underneath, which only gives way. Whoever slides in over
// it goes in gfx_over_current, {x, y, edge, strength}, strength 0 = nobody.
extern float gfx_slide_current[3];
extern float gfx_over_current[2][4];
// The light of the scene, for the GFX_FILM_* modes: what is read, what glows and the
// shadow it falls on (deck.c).
extern float gfx_light_current[3][3];
// Group opacity: must return to 1 when the group ends.
extern float gfx_opacity_group;

// Snapshot: renders a whole screen to a texture, so it can be redrawn
// as a single quad. It exists because the home stays visible through the
// detail screen's frame, and redrawing hero + ~20 cards every frame just to fill
// a 120px border dropped the app to 30fps. The home does not change while the
// detail is open, so it is enough to keep its image.
//
// Half resolution is deliberate: the snapshot appears darkened and only at the
// edges, and nobody can tell — but the fill cost drops to a quarter.
// Scissor clip: limits drawing to a rectangle of the screen. It serves to
// paint only the part that shows — in the detail, the card covers the center
// and the home behind it is only seen through the frame, so painting the
// whole screen underneath is wasted work.
void gfx_crop(float x, float y, float w, float h);

// --- ICONS -------------------------------------------------------------------
//
// The interface glyphs used to be DRAWN IN THE SHADER (GFX_EYE, GFX_SOURCES,
// the "+" made of two rectangles). Each one was a hand approximation of the
// original SVG, and the owner summed up the result like this: "these icons
// are really ugly, don't make this shit up, use real SVGs".
//
// Now they are the REAL FILES. The web app's .svg files were rasterized at
// 128px into deploy/app/art/icones/ (script /tmp/svg2png.py: injects
// width/height, swaps currentColor for white and calls sips). The PNG keeps
// the shape in the ALPHA, so gfx_icon draws with GFX_BRAND and the COLOR
// comes from the caller — the same file serves black on a white pill and
// white on a dark circle.
//
// `nome` is the basename without extension: "mais", "visto", "naovisto",
// "fontes", "play", "pause", "legenda", "audio", "aspecto", "avancar",
// "episodios", "trailer".
void gfx_icons_dir(const char *dirArt);
void gfx_icon(GfxRect r, const char *name_str, float cr, float cg, float cb, float ca);
void gfx_no_crop(void);

// Navigation glass: captures only the top center strip before drawing the bar
// and blurs into two 280x32 targets. Never captures the whole screen. Drawing
// returns to the original framebuffer/viewport, including on captures.
void gfx_glass_top_capture(void);
void gfx_glass_top_draw(GfxRect r, float radius);

int  gfx_snap_start(int w, int h);
unsigned int gfx_snap_texture(void);

// Blur by REDUCTION, in place of the mipmap. The mipmap looked like the cheap
// way out, but the art textures do not have power-of-two sides, and in GLES2
// the pyramid of an NPOT texture is poorly defined — the result was a pattern
// of vertical stripes on the page background, very visible against the
// reference. Here the art is drawn onto a tiny target and then stretched with
// linear filtering: the blur comes out smooth and costs one read per pixel.
// `via` picks the target: 0 = detail, 1 = home, 2 = Settings modal. The
// independent targets avoid overwriting the background of another screen
// still in use.
int  gfx_blur_start(int w, int h);
int  gfx_blur_available(int via);
void gfx_blur_generate(int via, unsigned int tex, float texAspect);
void gfx_blur_draw(int via, GfxRect r, float alpha);
void gfx_blur_end(void);
// Small BLURRED copy (96x54) of an art texture, for the "Desfocar nao
// assistidos" (blur unwatched) setting (#133). Generated on the first call and
// kept; later calls return the same texture. `chave` is the art's path, and
// together with the GL name it identifies the copy (the name alone comes back
// from glGenTextures with another image after an eviction). Draw it like any
// art, through GFX_CARD and with gfx_tex_aspect_current = tex_aspect(caminho):
// the copy keeps the WHOLE image and already comes out upright.
//
// Returns 0 while there is no copy (per-frame generation limit, or render
// target unavailable). In that case DO NOT draw the sharp art in its place —
// the setting exists to hide the spoiler; paint the card's background.
GLuint gfx_blurred(GLuint src, const char *key2);
int  gfx_snap_ok(void);        // 1 when the snapshot FBO exists
// The same, with the photograph already taken still there to be drawn (0: not
// possible, use gfx_snap_begin). gfx_snap_finish ends both.
int  gfx_snap_begin_over(void);
void gfx_snap_begin(void);   // redirects drawing to the snapshot
void gfx_snap_finish(void);  // goes back to the screen
void gfx_snap_draw(void);  // paints the snapshot covering the whole screen
// Same, at opacity `alfa` (0..1): the screen crossfade in app.c.
void gfx_snap_draw_alpha(float alpha);
void gfx_snap_end(void);

void gfx_size_target(int w, int h);   // real drawable, to restore the viewport
int  gfx_start(void);
void gfx_end(void);

// gfx_rect remembers the last texture it bound itself and skips repeated
// rebinds. Whoever binds or destroys a texture OUTSIDE it must notify it:
// pass the destroyed name, or 0 for "forget everything" (after an upload).
void gfx_tex_forget(GLuint tex);
// Call after using a GL program of your own (opening.c): gfx_rect caches which
// program and texture are current, and both changed behind its back.
void gfx_program_lost(void);

// Draws a rectangle. `foco` 0..1 controls specular/shadow; `parx/pary`
// shift the art inside the card (parallax); `raio` as a fraction of the shorter side.
// FRAME TELEMETRY. Zeroed by gfx_new_frame, once per frame.
//
// WHAT THESE NUMBERS HAVE ALREADY ANSWERED (measured on the TV, home scrolling, 1920x1080):
// the worst frame spent ~20ms inside app_draw and the suspicion was GL
// traversal. It was not: with 123 draws per frame, gfx_rect added up to 1.9ms
// — less than 10% of the frame. The cost was in layout/text CPU, outside this file.
//
// `gfx_fill` is what remains useful day to day: the note at the top of gfx.c
// says TWO full-screen layers dropped this Mali to ~40fps, and without
// measuring the area "how many full layers does this screen have" is a
// guess. Measured: home 1.4-1.9 fill screens; DETAIL 2.2-3.5 screens, with 2
// draws covering more than half the screen each. The detail screen is the one
// that runs near the limit.
//
// The fine clocks (gfx_ms_rect, tex_ms_search) sit behind NV_PERF_THIN
// because they cost TWO clock reads per draw — about 250 calls per frame just
// to measure. Turn on with -DNV_PERF_FINO when the question comes back.
extern int    gfx_n_rect;   // chamadas de gfx_rect
extern int    gfx_n_prog;   // trocas de programa GL (glUseProgram)
extern int    gfx_n_bind;   // trocas de textura (glBindTexture)
extern double gfx_ms_rect;  // ms of CPU inside gfx_rect
extern int    gfx_n_others;  // chamadas de recorte/FBO/desfoque
extern double gfx_ms_others; // ms of CPU at those GL points
extern double gfx_fill;      // area submetida no quadro, em telas cheias
extern int    gfx_n_full;   // draws covering >= 50% of the screen
void gfx_new_frame(void);

void gfx_rect(GfxRect r, GLuint tex, GfxMode mode, float focus,
              float parx, float pary, float radius,
              float cr, float cg, float cb, float ca);

// Readable shortcuts for the common cases.
void gfx_color(GfxRect r, float radius, float cr, float cg, float cb, float ca);
// The ambient light of the "Dinâmica imersiva" theme, full screen, with an
// extra `alfa` on top of the strength corviva already animates. It draws
// nothing outside it: the cost is zero in the other themes. main.c calls it
// right after glClear.
// Bakes the immersive light into the small frame. Call BEFORE the screen clear (see gfx.c).
void gfx_ambient_prepare(void);
void gfx_ambient(float alpha);
// Outline of `esp` PIXELS inside r: the ring's outer edge is the edge of r,
// so ring and fill on the same rect give a single border. `raio` is r's,
// normalized by the height, as in gfx_color.
void gfx_ring(GfxRect r, float radius, float esp,
              float cr, float cg, float cb, float ca);
// Portion of the ring filled clockwise, starting at the top.
// `progresso` goes from 0 to 1; the track can be drawn with gfx_ring.
void gfx_ring_progress(GfxRect r, float esp, float progress,
                        float cr, float cg, float cb, float ca);
// Focus ring OUTSIDE a piece: `folga` px of gap and `esp` px of stroke,
// concentric with it (the radius in pixels grows folga + esp). `raio` is the
// PIECE's. It is the way to draw a ring around a button, card or cell.
void gfx_ring_outside(GfxRect piece, float radius, float slack, float esp,
                   float cr, float cg, float cb, float ca);
// Focused card with a glass-like material: accent stain behind, translucent
// dark base, per-pixel gradient wash and a very light top reflection.
// The extra area is limited to a single focused item, never the whole screen.
void gfx_card_focus_glass(GfxRect r, float radius, float focus, float alpha,
                           float cr, float cg, float cb);
// The highlight light of the floating panels (see GFX_LIGHT): `raio` is that of
// the panel's corners, in the same fraction of the shorter side that gfx_color
// uses; (cx, cy) is the center of the light in pixels RELATIVE to the top-left
// corner of `r` (may be negative, so the light enters from outside); `alcance`
// is where it dies, in pixels. One draw the size of the panel — count it as
// such in gfx_fill.
void gfx_light_corner(GfxRect r, float radius, float cx, float cy, float reach,
                   float cr, float cg, float cb, float ca);
// Zeroes the rectangle's color AND alpha, with blend off, opening the surface to
// the video plane that sits behind it. See video.h.
void gfx_hole(GfxRect r);
// The same hole with rounded corners (radius as a fraction of the shorter side,
// like gfx_color): what falls outside the SDF keeps the surface's alpha and the
// video plane only shows through the rounded area.
void gfx_hole_radius(GfxRect r, float radius);
// Partly open, k = 0..1: what is drawn stays at 1 - k over the video.
void gfx_hole_fade(GfxRect r, float radius, float k);
// Multiplies the colour already in `r` by k (alpha untouched): dims drawn UI.
void gfx_multiply(GfxRect r, float k);
void gfx_texture(GfxRect r, GLuint tex);
// One eye: a black disc in front of a warm light, with a play sign in it.
// lookX/lookY -1..1, open 0..1.1 (a blink squeezes it), lid 0..1 (how far the
// upper lid is down; from 0.8 on only a line of light is left).
void gfx_eclipse_eye(float cx, float cy, float r, float lookX, float lookY, float open, float lid, float a);
// A thin ring with one bright bead at (dirX, dirY), a unit vector.
void gfx_eclipse_bead(float cx, float cy, float r, float dirX, float dirY, float open, float a);
// The player's eye and its ring of light (deck.c). r is the radius of the disc.
void gfx_film_eye(float cx, float cy, float r, float look, float eye, float a);
void gfx_film_ring(float cx, float cy, float r, float progress, float a);
// Light behind a card, seen only outside it. (lx, ly) is how far the light stands
// from the middle, in pixels: the frame is thickest on that side. radius as in gfx_color.
void gfx_eclipse_edge(GfxRect card, float radius, float lx, float ly, float cr, float cg, float cb, float a);
// Loading card: the skeleton surface with the light passing (GFX_SKELETON).
void gfx_skeleton(GfxRect r, float radius, float cr, float cg, float cb, float ca);

#endif
