// Card of NOVIDADES OF 1.1 — seven pages, one per topic.
//
// WHY IT EXISTS: 1.1 is not "just another screen". It brings the Agenda, the Biblioteca
// lists, the title page's panels, the Social consent
// question and updating through the app itself — and, along with that, it touches things
// that depend on the DEVICE: what each colored button does (or does not do) on each
// remote, what the Tizen package cannot do, what changes with and without the
// Homebrew Channel, and even how far this binary reaches on webOS 3, 4 and 5+. The owner
// asked for all of it at once: "a modal when entering the app saying about the new update
// to 1.1, explains everything, reminding about the difference in buttons".
//
// SIBLING OF rec_intro.c AND whatsnew.c: same anatomy (central card over the
// home, figure on the left, four feature lines on the right, marker file in the
// data folder, left/right move, three... here SEVEN dots say where the
// person is). Whoever has seen one of the others knows how to read this one without learning anything.
//
// SEVEN PAGES AND NOT ONE LONG ONE. The rule is rec_intro.c's taken seriously: a
// TV card is read standing up, and a page that needs more than four lines
// became a brochure. Each page here answers ONE question ("what is the Agenda?",
// "what does the yellow button do?"), and the one that did not fit in four lines was
// cut, not squeezed.
//
// OK ADVANCES, and only closes on the LAST — the same decision as rec_intro.c, for the same
// reason: in a multi-page card an OK that closes is a trap, because the
// remote's most natural gesture would erase six screens that the person would never know
// existed. Back closes at any point; nobody is obliged to read everything.
//
// THE MARKER IS PER CONTENT, not per version. "novidades-11.txt" covers THIS round.
// It does not reuse and does not overwrite "novidades-guia.txt": whoever saw the TV
// Guide card does not see that one again, and whoever never saw either receives
// only this one.
//
// NO FIGURE IS AN IMAGE. There is no SVG renderer in this app (see gfx.h), and
// the texture budget already lives pressed against the cap on the owner's TV (tex_cache.c).
// So each page draws a MINIATURE of the real screen with its primitives:
// the timeline comes out with schedule_ui.c's axis, node and numeral; the quality
// curve comes out with the SAME technique as series_audio.c (the shader has no
// rotation, so a polyline is a sequence of vertical rectangles); the progress
// bar comes out with update.c's track and fill; and the labels inside
// the miniatures are the i18n keys those screens already use ("Exibição",
// "Lista", "Atualizar agora"), never new text — so the figure cannot
// diverge from the screen in another language.
//
// EVERY CLAIM ABOUT A DEVICE WAS CHECKED IN THE CODE BEFORE BEING WRITTEN, and
// the ones that failed the test were left out. Where the source is:
//   red button       log.c:26 (scancode 486) and tools/tizen-shell.html:546
//                    (403 becomes a synthetic F9). log.c:19-24 says the
//                    ARRIVAL of the key on LG was never confirmed — and that is why
//                    page 6 says so, instead of promising.
//   green button     only exists in the Tizen shell (tizen-shell.html:522), and
//                    never reaches C. On LG there is no scancode 487 in src/.
//   yellow button    registered on Tizen (tizen-shell.html:349) and WITH NO HANDLER
//                    anywhere. It does nothing on either.
//   blue button      NV_SCANCODE_BLUE 489 (layout.h:87) — app.c:405, app.c:460,
//                    player.c:1285, guide.c:575. On Tizen what does this is
//                    CHANNEL + (tizen-shell.html:529), and saved_intro.c:296 already
//                    writes "CANAL +" under __EMSCRIPTEN__.
//   no root          update.c:266-272 — the app writes as uid 5152,
//                    /usr/bin/luna-send is rwx------ root, and what is left is
//                    luna-send-pub talking to the Homebrew Channel. It is the one
//                    that downloads the 36 MB, not us (update.c:273).
//   no installer     hasInstaller() (update.c:349) opens hbchannel's appinfo.json;
//                    without it the card loses the buttons and is left with only
//                    the address (update.c:536).
//   Tizen            AT_INSTALLS 0 (update.c:70) — there the card is always just a
//                    notice; no HDR/Dolby badge (video_tizen.c:846) and no
//                    zoom that cuts the black bar (video_tizen.c:68).
//   webOS 3/4/5+     README.md:19-99. 4 is MEASURED (C9, 60 fps); 5+ is
//                    REPORTED by those who have one (issue #26, B4 from 2024); 3 is a
//                    separate package from the webos3 branch. UPDATED on 16/09: the
//                    README still says "nobody here has a webOS 3", which
//                    remains true, but is no longer the only evidence — a
//                    tester ran it on a 3.4.3 and reported, and four
//                    pre-releases (exp.1..exp.4) came out of what he found. That is
//                    why this page's line says "relatado" (reported), the same level
//                    as webOS 5+, and not "experimental": the two cases are the
//                    same thing — it works on someone else's device, not
//                    on mine. What nobody here has is
//                    the device. Page 7 uses these three words on purpose.
//
// WHAT DID NOT GO IN, for being impossible to confirm: any performance number
// outside the C9, and the promise that red opens the panel on an LG.
#include "whatsnew11.h"
#include "schedule_ui.h"
#include "data.h"
#include "settings.h"
#include "gfx.h"
#include "text.h"
#include "anim.h"
#include "layout.h"
#include "lang.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define N11_FILE "novidades-11.txt"

// Same geometry as whatsnew.c and rec_intro.c — the family of announcements
// is recognizable from afar, and whoever has seen one knows where to look in this one.
#define N11_W        1440.0f
#define N11_H         800.0f
#define N11_X        ((NV_SCREEN_W - N11_W) * 0.5f)
#define N11_Y        ((NV_SCREEN_H - N11_H) * 0.5f)
#define N11_PAD        64.0f
#define N11_FIG_W     560.0f
#define N11_TXT_X     (N11_X + N11_PAD + N11_FIG_W + 56.0f)
#define N11_TXT_W     (N11_X + N11_W - N11_PAD - N11_TXT_X)
#define N11_FEAT_H    124.0f
#define N11_FEAT_ICO   64.0f
#define N11_OPEN_MS  280.0f
#define N11_CLOSE_MS 160.0f
#define N11_PAGE_MS    170.0f
#define N11_PAGES       7

static int   is_open, decided, page, direction;
static float entry, step = 1.0f;

int whatsnew11_is_open(void) { return is_open; }

// Writes the marker. Without a writable folder this is a no-op and the card comes back on the next
// startup; that is honest, and data.c already said in the log why there is no folder. Same
// choice as whatsnew.c and rec_intro.c.
static void markWatched(void) { data_write(N11_FILE, "1\n"); }

void whatsnew11_open(int page2) {
  is_open = 1;
  decided = 1;
  page = (page2 < 0 || page2 >= N11_PAGES) ? 0 : page2;
  direction = 0;
  step = 1.0f;
  entry = 1.0f;
}

void whatsnew11_first_turn(void) {
  char *s;
  if (decided) return;
  decided = 1;
  s = data_read(N11_FILE);
  if (s) { free(s); return; }
  is_open = 1;
  page = 0;
  direction = 0;
  step = 1.0f;
}

static void close_(void) {
  is_open = 0;
  markWatched();
}

static void go(int d) {
  int new2 = page + d;
  if (new2 < 0 || new2 >= N11_PAGES) return;
  page = new2;
  direction = d;
  // WITH REDUCED ANIMATIONS THE PAGE SWAPS DRY. The slide exists to say
  // "you moved"; whoever turns off animation still knows that from the footer
  // dots, and content that appears shifted and half transparent is
  // exactly what that setting asks not to happen.
  step = settings_animations_reduced() ? 1.0f : 0.0f;
}

void whatsnew11_event(const SDL_Event *e) {
  SDL_Keycode k;
  if (!is_open || e->type != SDL_KEYDOWN) return;
  k = e->key.keysym.sym;
  if (k == SDLK_LEFT)  { go(-1); return; }
  if (k == SDLK_RIGHT) { go(+1); return; }
  // OK ADVANCES UNTIL THE LAST, and closes there. See the note at the top.
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) {
    if (page < N11_PAGES - 1) go(+1);
    else close_();
    return;
  }
  if (k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE ||
      k == SDLK_DELETE || e->key.keysym.scancode == NV_SCANCODE_BACK) {
    close_();
    return;
  }
  // UP/DOWN are swallowed: there is nothing to focus, and leaking the key to the home would
  // move its focus from under the card. Same rule as whatsnew.c.
}

void whatsnew11_update(float dt, Uint32 now) {
  (void)now;
  if (step < 1.0f) step = anim_ramp(step, 1.0f, dt, N11_PAGE_MS);
  if (!is_open && entry < 0.002f) { entry = 0.0f; return; }
  if (settings_animations_reduced()) { entry = is_open ? 1.0f : 0.0f; return; }
  entry = anim_ramp(entry, is_open ? 1.0f : 0.0f, dt,
                       is_open ? N11_OPEN_MS : N11_CLOSE_MS);
}

// --- PRIMITIVES ---------------------------------------------------------------
//
// The polyline is the SAME TECHNIQUE as series_audio.c's: the shader has no rotation, so
// a slanted stretch becomes a sequence of overlapping vertical rectangles.
// Copied and not called from there because there it is `static` and lives next to the
// real panel — and this miniature must not be able to break that file.
// THE QUALITY ARC CURVE — smooth and continuous, and the two words cost
// different things.
//
// CONTINUOUS: the previous version drew each stretch as a STACK OF UP TO 10
// horizontal rectangles. Ten steps to cover a 60 px drop are 6 px steps,
// and at 3 meters that does not read as a line: it reads as a staircase. The owner saw it in
// the capture. Here the step is 1 px in x, and each sample is a rectangle that goes
// from this sample's y to the next one's — with a 1 px step the steps vanish
// inside the stroke's own thickness.
//
// SMOOTH: even with a 1 px step, connecting the points with STRAIGHT LINES leaves a kink at
// each episode. Catmull-Rom passes exactly through the points (it is not an approximation,
// like Bezier: the episode 4 rating is still drawn at the height of the episode 4
// rating) and arrives at them with the tangent given by the neighbors, so the kink
// becomes an inflection. At the ends the point is mirrored, otherwise the curve enters and leaves straight
// and the first and last rise differ from the middle ones.
//
// IT IS NOT `alt` THAT DRIVES the cost: it is ~330 rectangles per curve, all
// gfx_color without texture, and the C9's image panel already measures fill cost
// as the scarce resource. If one day this weighs, the place to save is the step (2 px still reads as a line), not the number of points.
static float cr1(float p0, float p1, float p2, float p3, float t) {
  float t2 = t * t, t3 = t2 * t;
  return 0.5f * ((2.0f * p1) + (-p0 + p2) * t +
                 (2.0f * p0 - 5.0f * p1 + 4.0f * p2 - p3) * t2 +
                 (-p0 + 3.0f * p1 - 3.0f * p2 + p3) * t3);
}

static void curve(float x0, float stepX, const float *ys, int n, float esp,
                  float r, float g, float b, float a) {
  float width = stepX * (float)(n - 1);
  int samples = (int)width, k;
  float ant = ys[0];
  if (n < 2 || samples < 2) return;
  for (k = 1; k <= samples; k++) {
    float u = (float)k / (float)samples * (float)(n - 1);
    int i = (int)u;
    float t = u - (float)i, yv;
    int i0, i3;
    if (i > n - 2) { i = n - 2; t = 1.0f; }
    i0 = i - 1; i3 = i + 2;
    // MIRROR the end instead of repeating the extreme: repeating, the entry
    // tangent is born zero and the first stretch comes out horizontal.
    yv = cr1(i0 < 0 ? 2.0f * ys[0] - ys[1] : ys[i0], ys[i], ys[i + 1],
             i3 > n - 1 ? 2.0f * ys[n - 1] - ys[n - 2] : ys[i3], t);
    { float cx = x0 + (float)(k - 1) / (float)samples * width;
      GfxRect s = { cx, (ant < yv ? ant : yv) - esp * 0.5f,
                    width / (float)samples + 1.0f,
                    fabsf(yv - ant) + esp };
      gfx_color(s, 0.0f, r, g, b, a); }
    ant = yv;
  }
}

static void disk(float cx, float cy, float d, float r, float g, float b,
                  float a) {
  GfxRect p = { cx - d * 0.5f, cy - d * 0.5f, d, d };
  gfx_color(p, 0.5f, r, g, b, a);
}

// Fake-text bar. Every figure here uses this for what is PROSE on the real
// screen — writing fake text on a miniature at 0.3 scale gives
// an illegible line that the eye tries to read and cannot, which is worse than a
// bar nobody tries to read.
static void bar(float x, float y, float w, float h, float lum, float a) {
  gfx_color((GfxRect){ x, y, w, h }, 0.5f, lum, lum + 0.01f, lum + 0.05f, a);
}

// This family's focus pill: FILLED light surface, no ring. Whoever
// draws text on top uses 17,17,17. See the FOCO note in schedule_ui.c.
// Ink that contrasts with the focus pill (0..255).
static int inkFocus(void) { float r,g,b; return (int)(settings_accent_ink(&r,&g,&b)*255.0f+0.5f); }
static void focusPill(GfxRect r, float radiusPx, float a) {
  float fr, fg, fb;
  settings_accent_ink(&fr, &fg, &fb);
  gfx_color(r, radiusPx / (r.w < r.h ? r.w : r.h), fr, fg, fb, a);
}

// --- FIGURE 1: the Agenda timeline -------------------------------------------
//
// schedule_ui.c's three columns in miniature: SEASON (day numeral + weekday),
// AXIS with one node per series, and CONTENT. The numeral and the node stay at the
// SAME y, which is what makes the column read as a calendar instead of a label — if
// this miniature loses that, it becomes the "stack of pills" that screen
// stopped being.
//
// THE ALARM CLOCK IS THE REAL ONE: schedule_ui_alarm, the same function that the screen
// and the reminder card call. Redrawing it here by hand would be a second
// alarm clock with the same name, free to diverge from the first.
static void figSchedule(float x, float y, float a, Uint32 now) {
  static const char *DAY[3] = { "16", "17", "19" };
  const float stepY = 104.0f, axisX = x + 92.0f, cx = x + 132.0f;
  const float cw = N11_FIG_W - 132.0f;
  float cr, cg, cb;
  int i;
  schedule_ui_color_reminder(1, 0, &cr, &cg, &cb);

  // The whole axis first, so the nodes fall on top of it.
  //
  // ZERO RADIUS, and this was PAID FOR in a capture: on a rectangle 3 px wide
  // by 232 tall the rounded SDF with radius 0.5 eroded the whole bar and
  // left a 50 px sliver at the height of the second node. A thin line is a
  // straight rectangle — and it is what series_audio.c already does in its polyline.
  gfx_color((GfxRect){ axisX - 2.0f, y + 16.0f, 4.0f, stepY * 2.0f + 28.0f },
          0.0f, 0.34f, 0.35f, 0.41f, a * 0.95f);

  for (i = 0; i < 3; i++) {
    float ry = y + (float)i * stepY;
    int focus = (i == 0);
    float ny = ry + 30.0f;
    GfxRect line = { cx, ry, cw, 84.0f };
    float lumText = focus ? 0.10f : 0.46f;

    // SEASON: the numeral is real text (a digit needs no translation) and
    // the word "hoje" (today) only on the first, as on the screen.
    { TxtLine t = txt_line(TXT_TITLE3, DAY[i],
                             focus ? 240 : 150, focus ? 242 : 154,
                             focus ? 248 : 165, 255);
      txt_draw_alpha(t, axisX - 30.0f - (float)t.w, ny - (float)t.h * 0.5f,
                         a); }
    if (focus) {
      TxtLine t = txt_line(TXT_MINI, i18n("today"),
                             (int)(cr * 255.0f), (int)(cg * 255.0f),
                             (int)(cb * 255.0f), 255);
      txt_draw_alpha(t, axisX - 30.0f - (float)t.w, ny + 20.0f, a * 0.95f);
    }

    // FOCUSED ROW: FILLED light surface and only on the content column.
    // Filling all the way to the axis, the axis and the numeral would vanish inside it — and that is the
    // defect schedule_ui.c describes and avoids.
    if (focus) focusPill(line, 14.0f, a);

    // Axis NODE: filled and larger on today's premiere. The other two must
    // beat the very axis they sit on — at 11 px and 0.42 they vanished inside
    // the line.
    disk(axisX, ny, focus ? 20.0f : 14.0f,
          focus ? cr : 0.56f, focus ? cg : 0.58f, focus ? cb : 0.64f, a);

    // CONTENT: 2:3 poster and three bars (title, episode, support).
    // THE FOCUSED ROW'S POSTER IS DARK, not light: at 0.80 over the 0.961
    // pill it became a ghost — the same stumbling block that rec_intro.c documents
    // ("the focused row's poster VANISHED inside the focus itself").
    gfx_color((GfxRect){ cx + 14.0f, ry + 12.0f, 40.0f, 60.0f }, 0.16f,
            focus ? 0.62f : 0.175f, focus ? 0.62f : 0.180f,
            focus ? 0.66f : 0.205f, a);
    bar(cx + 68.0f, ry + 18.0f, (cw - 160.0f) * (0.92f - 0.16f * (float)i),
          11.0f, lumText, a * 0.95f);
    bar(cx + 68.0f, ry + 38.0f, (cw - 160.0f) * (0.60f - 0.10f * (float)i),
          8.0f, focus ? 0.30f : 0.34f, a * 0.9f);
    bar(cx + 68.0f, ry + 54.0f, (cw - 160.0f) * (0.46f + 0.08f * (float)i),
          8.0f, focus ? 0.42f : 0.28f, a * 0.85f);

    // ALARM CLOCK: only on the two with the reminder on, as on the screen.
    if (i != 1) {
      GfxRect ic = { cx + cw - 56.0f, ry + 24.0f, 36.0f, 36.0f };
      float dr = cr, dg = cg, db = cb;
      // Over the light pill the full emerald vanishes; schedule_ui_color_reminder already
      // returns the dark variant when the background is light (second argument).
      if (focus) schedule_ui_color_reminder(1, 1, &dr, &dg, &db);
      schedule_ui_alarm(ic, 1, dr, dg, db, a, now, 0);
    }
  }
}

// --- FIGURE 2: the Biblioteca in LIST view ----------------------------------
//
// On top the strip of three library selectors from library.c, with the middle one focused; the
// pill carries the real LABEL and VALUE ("Exibição" / "Lista"), which are the
// keys of that screen — in English the figure changes along with it. Below, three
// rows of the new view (2:3 thumbnail on the left, whole row filled
// on focus), which is the difference the page announces.
static void figLists(float x, float y, float a) {
  const float pw = (N11_FIG_W - 2.0f * 12.0f) / 3.0f, ph = 62.0f;
  int i;
  for (i = 0; i < 3; i++) {
    GfxRect p = { x + (float)i * (pw + 12.0f), y, pw, ph };
    int focus = (i == 1);
    int color = focus ? inkFocus() : 179;
    if (focus) focusPill(p, 14.0f, a);
    else      gfx_color(p, 14.0f / ph, 1.0f, 1.0f, 1.0f, 0.06f * a);
    { TxtLine r = txt_line_cut(TXT_MINI,
        i18n(i == 0 ? "Source" : i == 1 ? "Display" : "Public lists"),
        color, color, color, 255, pw - 32.0f);
      txt_draw_alpha(r, p.x + 16.0f, p.y + 10.0f, a * 0.9f); }
    { int c2 = focus ? inkFocus() : 236;
      TxtLine v = txt_line_cut(TXT_CAPTION2,
        i18n(i == 0 ? "Trakt" : i == 1 ? "List" : "Search"),
        c2, c2, c2, 255, pw - 32.0f);
      txt_draw_alpha(v, p.x + 16.0f, p.y + 30.0f, a); }
  }

  // THE ROW IS THE NEW VIEW, so it is the subject of the figure and gets
  // the size: 84 px tall with the 2:3 thumbnail of 44x66, which are the measures
  // of library.c (BIB_LIN_H 108, mini 64x96) scaled down by the same factor.
  for (i = 0; i < 3; i++) {
    float ry = y + ph + 28.0f + (float)i * 96.0f;
    GfxRect l = { x, ry, N11_FIG_W, 84.0f };
    int focus = (i == 0);
    float lum = focus ? 0.12f : 0.48f;
    if (focus) focusPill(l, 14.0f, a);
    gfx_color((GfxRect){ x + 14.0f, ry + 9.0f, 44.0f, 66.0f }, 0.18f,
            focus ? 0.62f : 0.175f, focus ? 0.62f : 0.180f,
            focus ? 0.66f : 0.205f, a);
    bar(x + 74.0f, ry + 24.0f, (N11_FIG_W - 160.0f) * (0.88f - 0.18f * (float)i),
          12.0f, lum, a * 0.95f);
    bar(x + 74.0f, ry + 50.0f, (N11_FIG_W - 160.0f) * (0.44f + 0.09f * (float)i),
          9.0f, focus ? 0.34f : 0.30f, a * 0.85f);
  }
}

// --- FIGURE 3: the quality arc and the dropout radar ------------------------
//
// series_audio.c's two panels stacked, with the SHAPE they would have in
// a real season: a rating that falls in the middle and rises at the end, retention that falls
// monotonically. The two series are invented and can only be (there is no network here);
// what cannot be invented is the SHAPE, and it is the one from there.
//
// BOTH SCALES ARE NORMALIZED, and that was the fix the first
// capture demanded: drawn on an absolute scale (0 to 10 and 0 to 100%) the two
// series used a third of the panel's height and came out FLAT — two
// nearly straight lines say neither "the season improved" nor "people dropped out", which is
// the only thing this figure has to say. series_audio.c does the same in the
// real panels, for the same reason.
static void figAudience(float x, float y, float a) {
  // BOTH VECTORS ALREADY COME NORMALIZED from 0 to 1 — the panel's useful height. In the
  // first capture they carried the raw magnitude (rating 5.8 to 9.8 out of 10;
  // retention 100% to 64%) and the two series used less than half the height:
  // they came out FLAT, and a flat curve does not say "the season improved". Normalizing
  // here is what series_audio.c does in the real panels.
  static const float RATING[8] = { 0.34f, 0.10f, 0.52f, 0.42f,
                                 0.66f, 0.58f, 0.86f, 1.00f };
  static const float RET[8]  = { 1.00f, 0.78f, 0.66f, 0.60f,
                                 0.54f, 0.49f, 0.45f, 0.41f };
  const float pw = N11_FIG_W, altA = 176.0f, altB = 168.0f;
  const float px = x + 26.0f, plw = pw - 52.0f, stepX = plw / 7.0f;
  float ar, ag, ab;
  int i;
  settings_accent(&ar, &ag, &ab);

  // --- ARCO DE QUALIDADE ----------------------------------------------------
  gfx_color((GfxRect){ x, y, pw, altA }, 18.0f / altA, 0.105f, 0.108f, 0.122f, a);
  { TxtLine t = txt_line(TXT_MINI, i18n("episode rating"),
                           150, 154, 165, 255);
    txt_draw_alpha(t, px, y + 14.0f, a * 0.9f); }
  { float base = y + altA - 34.0f, top = y + 62.0f, alt = base - top;
    // Dashed reference: the season's average. Without it the curve is just a
    // pretty drawing — and with it you can see WHICH episodes ended up above.
    float media = 0.0f;
    for (i = 0; i < 8; i++) media += RATING[i];
    media /= 8.0f;
    { float k, ym = base - media * alt;
      for (k = 0.0f; k < plw; k += 20.0f) {
        float lg = 11.0f;
        if (k + lg > plw) lg = plw - k;
        gfx_color((GfxRect){ px + k, ym, lg, 2.0f }, 0.0f,
                0.42f, 0.44f, 0.50f, a * 0.45f);
      } }
    { float ys[8];
      for (i = 0; i < 8; i++) ys[i] = base - RATING[i] * alt;
      curve(px, stepX, ys, 8, 5.0f, ar, ag, ab, a); }
    // ALL POINTS THE SAME SIZE. The last one was drawn at 18 px
    // against the others' 11, to "finish" the curve — and on a miniature that
    // does not read as emphasis, it reads as a misplaced bubble at the end of a line that
    // already ends on its own. A smooth curve does not need a fat end point.
    for (i = 0; i < 8; i++)
      disk(px + (float)i * stepX, base - RATING[i] * alt,
            9.0f, 0.95f, 0.96f, 0.98f, a); }

  // --- RADAR DE DESISTENCIA -------------------------------------------------
  { float by = y + altA + 20.0f;
    // THE BASE GOES DOWN AND THE TOP GOES UP: before, the bars lived in a 76 px strip
    // in the middle of a 168 panel, and half the panel was left empty below them.
    // A short bar in the middle of empty space does not read as a bar, it reads as a smudge.
    float base = by + altB - 22.0f, top = by + 46.0f, alt = base - top;
    float bw = stepX * 0.44f;
    gfx_color((GfxRect){ x, by, pw, altB }, 18.0f / altB, 0.105f, 0.108f, 0.122f, a);
    { TxtLine t = txt_line(TXT_MINI, i18n("who stays"),
                             150, 154, 165, 255);
      txt_draw_alpha(t, px, by + 14.0f, a * 0.9f); }
    for (i = 0; i < 8; i++) {
      // E1 IS THE DENOMINATOR — it is worth 100% by definition, and that is why it is the
      // only full bar. The others are the same color with less alpha: the drop
      // has to be read in the HEIGHT, not in the hue.
      float h = RET[i] * alt;
      GfxRect b = { px + (float)i * stepX - bw * 0.5f, base - h, bw, h };
      // THE RADIUS IS A FRACTION OF THE HEIGHT — not of the shorter side. The previous version
      // divided by min(width,height) thinking that would give a constant
      // pixel size, and the result is in the capture the owner sent: the first
      // bar came out a full capsule and the last ones almost a rectangle. The SDF's `r`
      // (see FS_SDF in gfx.c) lives in the space where the HEIGHT is worth 1, so
      // 8/min() on a tall, narrow bar asks for 8/29 of the HEIGHT, which is 20 px,
      // and not 8. Dividing by the height gives 8 px on any bar.
      //
      // The cap is not 0.5 but half of the WIDTH measured on the same scale: on a
      // bar wider than tall, 0.5 of the height would still leave the corner straight
      // horizontally.
      float radius = h > 0.1f ? 8.0f / h : 0.5f;
      float ceiling = h > 0.1f ? 0.5f * bw / h : 0.5f;
      if (radius > 0.5f) radius = 0.5f;
      if (radius > ceiling) radius = ceiling;
      gfx_color(b, radius, ar, ag, ab, a * (i == 0 ? 0.92f : 0.50f));
    } }
}

// --- FIGURE 4: the Social consent question ----------------------------------
//
// The SOCIAL tab open with the question occupying the whole list, as
// saved_panel.c builds it: no recommendation underneath, because "a question that
// can be ignored by scrolling the screen was not asked". The "NAO" (NO) comes FIRST and takes the
// focus — it is the default answer there, and inverting that here would teach the opposite of the
// screen.
static void figSocial(float x, float y, float a) {
  const float e = 0.62f, pw = 776.0f * e, pad = 44.0f * e;
  float px = x + (N11_FIG_W - pw) * 0.5f, tx, ty, th;
  int i;
  float ar, ag, ab;
  GfxRect p = { px, y, pw, 396.0f };
  settings_accent(&ar, &ag, &ab);

  gfx_color(p, 0.036f, 0.075f, 0.078f, 0.088f, a);
  gfx_rect(p, 0, GFX_RING, 0, 2.0f / pw, 0, 0.036f, 0.32f, 0.34f, 0.40f,
           a * 0.7f);

  // Tab row, with SOCIAL open — same scale as rec_intro.c:figPanel.
  tx = px + pad; ty = y + 56.0f * e; th = 52.0f * e;
  for (i = 0; i < 2; i++) {
    int active = (i == 1), color = active ? 20 : 176;
    TxtLine t = txt_line(TXT_MINI, i18n(i == 0 ? "SAVED" : "SOCIAL"),
                           color, color, color, 255);
    GfxRect pil = { tx, ty, (float)t.w + 44.0f * e, th };
    if (active) gfx_color(pil, NV_RADIUS_PILL, ar, ag, ab, a);
    else       gfx_color(pil, NV_RADIUS_PILL, 1.0f, 1.0f, 1.0f, 0.04f * a);
    txt_draw_alpha(t, pil.x + 22.0f * e, ty + (th - (float)t.h) * 0.5f, a);
    tx += pil.w + 14.0f * e;
  }

  // The statement, in two bars: the question is prose on the real screen.
  bar(px + pad, y + 118.0f, pw - pad * 2.0f, 12.0f, 0.52f, a * 0.95f);
  bar(px + pad, y + 142.0f, (pw - pad * 2.0f) * 0.72f, 9.0f, 0.32f, a * 0.9f);

  // The two answers, with the REAL labels and the "nao" (no) in focus.
  for (i = 0; i < 2; i++) {
    GfxRect l = { px + pad, y + 190.0f + (float)i * 76.0f,
                  pw - pad * 2.0f, 62.0f };
    int focus = (i == 0), color = focus ? inkFocus() : 236;
    TxtLine t = txt_line_cut(TXT_CAPTION2,
        i18n(focus ? "No, I do not want to appear" : "Yes, you can show me"),
        color, color, color, 255, l.w - 56.0f);
    if (focus) focusPill(l, 14.0f, a);
    else      gfx_color(l, 14.0f / l.h, 0.176f, 0.180f, 0.196f, a);
    txt_draw_alpha(t, l.x + 28.0f, l.y + (l.h - (float)t.h) * 0.5f, a);
  }
}

// --- FIGURE 5: the TWO states of the update card ----------------------------
//
// It is the figure that carries the whole page, because the difference between having and not
// having the Homebrew Channel is not a sentence: it is a card with buttons and a bar versus
// a card with an address. The two drawn together, one over the other, with
// update.c's track and fill (NV_RADIUS_PILL, accent on the fill).
static void figUpdate(float x, float y, float a) {
  const float pw = N11_FIG_W;
  float ar, ag, ab;
  settings_accent(&ar, &ag, &ab);

  // --- WITH installer: progress bar and the two buttons.
  { GfxRect c = { x, y, pw, 236.0f };
    float bx = x + 24.0f;
    int i;
    gfx_color(c, 16.0f / c.h, 0.105f, 0.108f, 0.122f, a);
    bar(bx, y + 26.0f, 190.0f, 14.0f, 0.55f, a * 0.95f);
    { TxtLine t = txt_line(TXT_MINI, i18n("Installing..."),
                             232, 236, 246, 255);
      txt_draw_alpha(t, bx, y + 58.0f, a * 0.95f); }
    { GfxRect rail = { bx, y + 92.0f, pw - 48.0f - 70.0f, 10.0f };
      GfxRect full  = { bx, y + 92.0f, (pw - 48.0f - 70.0f) * 0.62f, 10.0f };
      gfx_color(rail, NV_RADIUS_PILL, 1.0f, 1.0f, 1.0f, 0.14f * a);
      gfx_color(full, NV_RADIUS_PILL, ar, ag, ab, a);
      { TxtLine t = txt_line(TXT_MINI, "62%", 200, 204, 214, 255);
        txt_draw_alpha(t, rail.x + rail.w + 16.0f, y + 86.0f,
                           a * 0.95f); } }
    for (i = 0; i < 2; i++) {
      int focus = (i == 0), color = focus ? inkFocus() : 236;
      TxtLine t = txt_line(TXT_MINI,
          i18n(focus ? "Update now" : "Later"), color, color, color, 255);
      GfxRect b = { bx, y + 142.0f, (float)t.w + 48.0f, 54.0f };
      if (focus) focusPill(b, 27.0f, a);
      else      gfx_color(b, NV_RADIUS_PILL, 0.176f, 0.176f, 0.196f, a);
      txt_draw_alpha(t, b.x + 24.0f, b.y + (54.0f - (float)t.h) * 0.5f, a);
      bx += b.w + 14.0f;
    } }

  // --- WITHOUT installer: the same card with no button at all. Lower and
  // dimmer on purpose — the page says this is the poor case, and the figure
  // must not give the two the same weight.
  { float y2 = y + 258.0f;
    GfxRect c = { x, y2, pw, 132.0f };
    gfx_color(c, 16.0f / c.h, 0.085f, 0.088f, 0.098f, a);
    bar(x + 24.0f, y2 + 24.0f, 190.0f, 14.0f, 0.38f, a * 0.85f);
    { TxtLine t = txt_line_cut(TXT_MINI,
        "betternuvio.vercel.app",
        150, 154, 165, 255, pw - 48.0f);
      txt_draw_alpha(t, x + 24.0f, y2 + 58.0f, a * 0.85f); }
    { TxtLine t = txt_line(TXT_MINI, i18n("OK to close"),
                             132, 136, 146, 255);
      txt_draw_alpha(t, x + pw - 24.0f - (float)t.w, y2 + 92.0f,
                         a * 0.8f); } }
}

// --- FIGURE 6: the remote's colored row -------------------------------------
//
// The remote seen from the front, only the part that matters: the D-pad ring with the OK
// in the middle and, below, the four color keys. The one LG uses (BLUE) is
// FILLED; the ones that do nothing on the device are a RING, with the middle hollowed out —
// the only way to say "exists but does not respond" without writing anything inside
// a 40 px circle. The caption below says which is which.
static void figControl(float x, float y, float a) {
  static const float COLOR[4][3] = { { 0.86f, 0.24f, 0.24f },
                                   { 0.30f, 0.74f, 0.38f },
                                   { 0.92f, 0.76f, 0.20f },
                                   { 0.30f, 0.56f, 0.94f } };
  // 1 = does something on at least one of the two TVs and is FILLED; 0 = ring only.
  static const int LIVE[4] = { 1, 1, 0, 1 };
  const float ctlW = 176.0f, ctlH = 350.0f;
  float cx = x + (N11_FIG_W - ctlW) * 0.5f, middle = cx + ctlW * 0.5f;
  GfxRect body_text = { cx, y, ctlW, ctlH };
  int i;

  // THE RADIUS IS A FRACTION OF THE HEIGHT (see FS_SDF in gfx.c: the `r` lives in the space
  // where the height is worth 1). This comment said "shorter side" and was wrong:
  // 40/176 here does not ask for 40 px, it asks for 0.227 of the height, which is 79 px. Since
  // what was wanted was precisely well-rounded ends, the NUMBER stayed — what
  // changes is to stop telling a lie about it to whoever comes next.
  gfx_color(body_text, 40.0f / ctlW, 0.125f, 0.128f, 0.142f, a);

  // D-pad ring and the OK in the middle, only so the object is recognizable as a
  // remote before anyone reads a word.
  //
  // THREE DISCS, and not a GFX_RING. The owner looked at the screen running and said
  // this ring was "not smoothly round": it came out with a straight side, an octagon. The
  // note ten lines below already said that about the colored buttons and I left the
  // D-pad out thinking 8 px in 124 was thin enough — it was not. Here
  // there is nothing to adjust: a full disc with the background disc inside gives an
  // exact ring at any diameter, because both sides of the thickness are the same
  // circle edge that GFX_COLOR already draws smooth.
  { disk(middle, y + 108.0f, 124.0f, 0.30f, 0.31f, 0.36f, a);
    disk(middle, y + 108.0f, 108.0f, 0.125f, 0.128f, 0.142f, a);
    disk(middle, y + 108.0f, 54.0f, 0.20f, 0.21f, 0.24f, a); }

  // THE COLOR ROW, which is the page's subject.
  //
  // THE INERT BUTTON IS TWO DISCS, and not a GFX_RING: the first capture came out
  // with a rounded square in place of the circle. The ring with radius 0.5 ONLY gives a
  // circle when the thickness is small relative to the diameter (the
  // D-pad ring, 8 px in 124, comes out round); at 3.6 px in 26 it erodes the corners and
  // becomes a squircle. A color disc with a disc of the BODY's COLOR inside gives
  // the exact ring, at any size.
  for (i = 0; i < 4; i++) {
    float bx = middle - 54.0f + (float)i * 36.0f, by = y + 232.0f;
    disk(bx, by, 30.0f, COLOR[i][0], COLOR[i][1], COLOR[i][2],
          a * (LIVE[i] ? 1.0f : 0.85f));
    if (!LIVE[i]) disk(bx, by, 19.0f, 0.125f, 0.128f, 0.142f, a);
  }
  // Two anonymous keys below, only so the color row is not the
  // end of the remote — on a real remote it never is.
  for (i = 0; i < 2; i++)
    gfx_color((GfxRect){ middle - 62.0f + (float)i * 68.0f, y + 288.0f, 56.0f, 22.0f },
            0.5f, 0.20f, 0.21f, 0.24f, a * 0.8f);

  // CAPTION: what filled and hollow mean. In TXT_CAPTION2 and not TXT_MINI
  // — it is the only thing that explains the figure, and at 3 m the MINI here is already the limit.
  { float ly = y + ctlH + 30.0f;
    disk(x + 16.0f, ly + 11.0f, 22.0f, 0.86f, 0.87f, 0.90f, a * 0.95f);
    { TxtLine t = txt_line(TXT_CAPTION2, i18n("does something"),
                             186, 190, 200, 255);
      txt_draw_alpha(t, x + 40.0f, ly, a * 0.9f); }
    disk(x + 268.0f, ly + 11.0f, 22.0f, 0.86f, 0.87f, 0.90f, a * 0.95f);
    disk(x + 268.0f, ly + 11.0f, 14.0f, 0.075f, 0.078f, 0.088f, a);
    { TxtLine t = txt_line(TXT_CAPTION2, i18n("does nothing"),
                             186, 190, 200, 255);
      txt_draw_alpha(t, x + 292.0f, ly, a * 0.9f); } }
}

// --- FIGURE 7: the app inside the TV, and the caption of the three certainties ---
//
// The TV with the app in miniature states the subject ("this app, on your device") and the
// CAPTION below says the one thing the right column cannot say
// alone: that MEASURED, REPORTED and EXPERIMENTAL are three different degrees of
// certainty, and not three synonyms for "works".
//
// The first version of this figure repeated, below the TV, the four platform
// names that are already in the titles on the right. Two identical lists side
// by side do not inform twice as much: they inform half, because the eye reads the second
// looking for the difference and finds none.
static void figDevices(float x, float y, float a) {
  // TWO DEGREES, not three. The caption had "experimental" for webOS 3; it
  // became "relatado" (reported) on 16/09, when a tester confirmed on a 3.4.3, and
  // a caption with a level that no line on the right uses is worse than no
  // caption: the eye looks for what it refers to and finds nothing.
  static const char *LEVEL[2] = { "medido aqui", "relatado" };
  const float tvW = 448.0f, tvH = 262.0f;
  float tx = x + (N11_FIG_W - tvW) * 0.5f;
  float ar, ag, ab;
  int i;
  settings_accent(&ar, &ag, &ab);

  gfx_color((GfxRect){ tx, y, tvW, tvH }, 12.0f / tvH, 0.20f, 0.21f, 0.24f, a);
  gfx_color((GfxRect){ tx + 9.0f, y + 9.0f, tvW - 18.0f, tvH - 18.0f },
          8.0f / (tvH - 18.0f), 0.055f, 0.057f, 0.065f, a);
  gfx_color((GfxRect){ tx + tvW * 0.5f - 50.0f, y + tvH + 3.0f, 100.0f, 11.0f },
          0.5f, 0.20f, 0.21f, 0.24f, a);

  // The app inside it: hero on top and a row of posters below.
  { float sx = tx + 24.0f, sy = y + 24.0f, sw = tvW - 48.0f;
    gfx_color((GfxRect){ sx, sy, sw, 100.0f }, 0.06f, 0.14f, 0.145f, 0.17f, a);
    bar(sx + 16.0f, sy + 28.0f, sw * 0.44f, 13.0f, 0.60f, a * 0.95f);
    bar(sx + 16.0f, sy + 54.0f, sw * 0.28f, 9.0f, 0.34f, a * 0.9f);
    for (i = 0; i < 5; i++) {
      GfxRect c = { sx + (float)i * 78.0f, sy + 118.0f, 66.0f, 66.0f };
      // THE FIVE POSTERS ARE THE SAME COLOR. In the first capture I varied only the
      // RED channel with the index, and the row came out fading to brown —
      // a color that exists nowhere in this interface. Varying
      // luminance is varying all three channels together.
      float lum = 0.19f + 0.022f * (float)i;
      if (i == 1)
        gfx_color((GfxRect){ c.x - 5.0f, c.y - 5.0f, c.w + 10.0f, c.h + 10.0f },
                0.14f, ar, ag, ab, a);
      gfx_color(c, 0.14f, lum, lum + 0.005f, lum + 0.035f, a);
    } }

  // THE CAPTION OF THE TWO DEGREES: FILLED disc for what was measured on this
  // device, HOLLOW disc for what only exists as someone else's report.
  // The difference between the two is the whole thing this figure has to say.
  for (i = 0; i < 2; i++) {
    float ly = y + tvH + 42.0f + (float)i * 44.0f;
    disk(x + 16.0f, ly + 11.0f, 22.0f, ar, ag, ab, a);
    if (i) disk(x + 16.0f, ly + 11.0f, 14.0f, 0.075f, 0.078f, 0.088f, a);
    { TxtLine t = txt_line(TXT_CAPTION2, i18n(LEVEL[i]), 200, 200, 200, 255);
      txt_draw_alpha(t, x + 40.0f, ly, a * 0.95f); }
  }
}

// A feature line: icon in a disc + title + description of up to 2 lines.
// Same design and measures as whatsnew.c and rec_intro.c.
static float feature(float x, float y, float w, const char *icon,
                     const char *ttl, const char *desc, float a) {
  gfx_color((GfxRect){ x, y + 6.0f, N11_FEAT_ICO, N11_FEAT_ICO },
          0.5f, 0.13f, 0.15f, 0.19f, a);
  gfx_icon((GfxRect){ x + 15.0f, y + 21.0f, 34.0f, 34.0f },
            icon, 0.62f, 0.80f, 0.96f, a);
  { TxtLine t = txt_line_cut(TXT_CALLOUT, i18n(ttl), 246, 247, 252, 255,
                                 w - N11_FEAT_ICO - 20.0f);
    txt_draw_alpha(t, x + N11_FEAT_ICO + 20.0f, y + 4.0f, a); }
  { float h = txt_block(TXT_CAPTION, i18n(desc), 176, 180, 190,
                        x + N11_FEAT_ICO + 20.0f, y + 40.0f,
                        w - N11_FEAT_ICO - 20.0f, 27.0f, a * 0.95f, 2);
    return h > N11_FEAT_H - 40.0f ? h + 40.0f : N11_FEAT_H; }
}

// The seven dots. The active one is LARGER and comes out in the theme color; the others are gray —
// never a hard-coded white. Same rule as rec_intro.c; only the step shrank, from
// 30 to 26, because seven dots at 30 touched the right footer.
static void points(float x, float y, float a) {
  float ar, ag, ab;
  int i;
  settings_accent(&ar, &ag, &ab);
  for (i = 0; i < N11_PAGES; i++) {
    float d = (i == page) ? 16.0f : 10.0f;
    GfxRect p = { x + (float)i * 26.0f + (16.0f - d) * 0.5f,
                  y + (16.0f - d) * 0.5f, d, d };
    if (i == page) gfx_color(p, 0.5f, ar, ag, ab, a);
    else             gfx_color(p, 0.5f, 0.34f, 0.35f, 0.40f, a * 0.9f);
  }
}

// THE PAGE TITLE and the TOP OF THE FIGURE move together: each miniature has its
// own height, and a single origin would leave the remote's one pressed against the footer and the
// Agenda's one floating. The table lives here, and not scattered over seven `if`s.
//
// ALL SEVEN GOT +36 on 16/09: the owner saw the capture and said the title
// was glued to the figure. The title is TXT_TITLE3 drawn from
// N11_Y+96, so with the figure starting at 152 little more than 20 px of
// slack was left under the baseline — the figure read as part of the title. It is not
// possible to touch only the smaller one: the distance has to be the SAME in all seven, otherwise
// the page change makes the title jump.
static const float FIG_Y[N11_PAGES] = {
  232.0f, 208.0f, 200.0f, 212.0f, 208.0f, 190.0f, 188.0f
};

static const char *titlePage(int p) {
  switch (p) {
    case 0:  return "Schedule and reminders";
    case 1:  return "Lists in the Library";
    case 2:  return "On a title's page";
    case 3:  return "Who can find you";
    case 4:  return "Updating from the app";
    case 5:  return "The coloured buttons";
    default: return "Your TV";
  }
}

void whatsnew11_draw(Uint32 now) {
  float a = anim_smooth(entry), dy, y, ap, dx;
  if (entry < 0.002f) return;

  gfx_color((GfxRect){ 0, 0, NV_SCREEN_W, NV_SCREEN_H }, 0.0f, 0, 0, 0,
          0.72f * entry);

  dy = (1.0f - a) * 36.0f;
  // FLOATING CARD in the "new look" (menu.c, 21/09/2026): 28 px corners
  // by the shorter side (the height), translucent background and ONE diffuse light in the
  // highlight color coming in from the top-left corner, attached to the card's corners
  // (GFX_LIGHT). With the full-screen veil already paid for, it is the last big layer here.
  { GfxRect p = { N11_X, N11_Y + dy, N11_W, N11_H };
    float ar, ag, ab; settings_accent(&ar, &ag, &ab);
    gfx_color(p, 28.0f / N11_H, 0.055f, 0.058f, 0.068f, 0.94f * a);
    gfx_light_corner(p, 28.0f / N11_H, N11_H * 0.1f, -N11_H * 0.1f, N11_H * 0.65f, ar, ag, ab, 0.22f * a);
    gfx_crop(N11_X, N11_Y + dy, N11_W, N11_H); }

  // THE PAGE CHANGE IS A SHORT SLIDE, in the direction of the key: without it seven
  // pages look like the SAME screen flashing different text, and the person loses the
  // sense of having moved. With "reduce animations" the `passo` is already born at 1 (see
  // go()), so dx is 0 and ap is `a`: the page swaps dry, without transparency.
  { float s = anim_smooth(step);
    dx = (1.0f - s) * 44.0f * (float)(direction >= 0 ? 1 : -1);
    ap = a * (0.30f + 0.70f * s); }

  // --- figure column ------------------------------------------------------
  { float fx = N11_X + N11_PAD + dx, fy = N11_Y + dy + FIG_Y[page];
    { TxtLine t = txt_line(TXT_CAPTION2, i18n("NEW IN 1.1"),
                             150, 154, 165, 255);
      txt_draw_alpha(t, fx, N11_Y + dy + 64.0f, ap * 0.92f); }
    { TxtLine t = txt_line_cut(TXT_TITLE3, i18n(titlePage(page)),
                                   246, 247, 252, 255, N11_FIG_W);
      txt_draw_alpha(t, fx, N11_Y + dy + 96.0f, ap); }
    switch (page) {
      case 0:  figSchedule(fx, fy, ap, now); break;
      case 1:  figLists(fx, fy, ap);        break;
      case 2:  figAudience(fx, fy, ap);     break;
      case 3:  figSocial(fx, fy, ap);        break;
      case 4:  figUpdate(fx, fy, ap);     break;
      case 5:  figControl(fx, fy, ap);      break;
      default: figDevices(fx, fy, ap);     break;
    } }

  // --- coluna de recursos ----------------------------------------------------
  y = N11_Y + dy + 96.0f;
  { float fx = N11_TXT_X + dx, fw = N11_TXT_W;
    switch (page) {
      case 0:
        y += feature(fx, y, fw, "menu_agenda",
              "A timeline",
              "The shows you follow in airing order, with the day, the episode and how long the wait is.", ap);
        y += feature(fx, y, fw, "lembrete",
              "Remind me, on the show's page",
              "The alarm clock beside the play button marks the next episode. Green when it is on.", ap);
        y += feature(fx, y, fw, "oculto",
              "The reminder lives in the app",
              "No TV wakes a closed app. On the day of the episode, the reminder appears as soon as you open Roroflix.", ap);
        y += feature(fx, y, fw, "check",
              "Focus got clearer",
              "What is selected is now filled, never outlined, across the whole interface.", ap);
        break;
      case 1:
        y += feature(fx, y, fw, "menu_library",
              "Three sources, one place",
              "Your Trakt lists, the folders in your Nuvio account, and what you track on Simkl.", ap);
        y += feature(fx, y, fw, "menu_search",
              "Search anyone's list",
              "Trakt's public lists come in through search. No account needed.", ap);
        y += feature(fx, y, fw, "mais",
              "Pin it, or send it Home",
              "A good list stays pinned in the Library, or becomes a row on the home screen.", ap);
        y += feature(fx, y, fw, "aspecto",
              "Posters or list",
              "The Display selector swaps the grid for one line per title, and remembers the choice.", ap);
        break;
      case 2:
        y += feature(fx, y, fw, "menu_profile",
              "Quality arc",
              "Every episode's rating across the season, as a curve, straight from Trakt.", ap);
        y += feature(fx, y, fw, "naovisto",
              "Drop-off radar",
              "How many people still tick episode N after ticking the first one.", ap);
        y += feature(fx, y, fw, "legenda",
              "Memorable lines",
              "The lines that stuck, from Wikiquote. A title with no page shows no section.", ap);
        y += feature(fx, y, fw, "menu_guide",
              "Production facts",
              "Budget, box office, awards and filming locations, all from Wikidata.", ap);
        break;
      case 3:
        y += feature(fx, y, fw, "visto",
              "The app asks first",
              "The first time you open the Social tab it asks, and \"no\" is the first option.", ap);
        y += feature(fx, y, fw, "recomendar",
              "Only people who already know you",
              "Say yes and you appear to people who have your contact or follow you on Trakt. To nobody else.", ap);
        y += feature(fx, y, fw, "oculto",
              "Nobody sees what you watch",
              "Name and photo, nothing else. What you watched, saved or recommended never leaves this TV.", ap);
        y += feature(fx, y, fw, "menu_settings",
              "Change it whenever",
              "The switch is at the end of the Social tab. One OK turns it off.", ap);
        break;
      case 4:
        y += feature(fx, y, fw, "menu_settings",
              "The app tells you about a new version",
              "It checks GitHub once the home screen is up, and shows what changed.", ap);
        y += feature(fx, y, fw, "addon",
              "With the Homebrew Channel, it installs itself",
              "Update now hands the package to the Homebrew Channel. The bar shows progress to the end.", ap);
        y += feature(fx, y, fw, "oculto",
              "Without it, the notice and the address",
              "Roroflix does not run as root and cannot reach the TV's installer. The card shows where to download.", ap);
        y += feature(fx, y, fw, "pause",
              "On Samsung, always manual",
              "The .wgt lives inside the TV's browser, which installs no widgets. There the card is notice only.", ap);
        break;
      case 5:
        // THE PHRASES ARE SHORT because txt_block cuts at the SECOND line.
        //
        // And they say what the key DOES, not how much proof I have that it
        // arrives: the owner read the first version ("confirmed on Samsung; on LG the
        // key is wired, but unconfirmed") and said it was amateur stuff.
        // Degree of evidence is my problem, not the problem of whoever is on the couch.
        y += feature(fx, y, fw, "menu_settings",
              "RED · the log",
              "Opens the log panel over any screen. That is where the screenshot comes from when something goes wrong.", ap);
        y += feature(fx, y, fw, "menu_library",
              "BLUE · Saved and the guide",
              "On LG it opens Saved, opens the guide on a live channel, and returns from the small player. On Samsung that is CHANNEL UP.", ap);
        y += feature(fx, y, fw, "addon",
              "GREEN · Samsung only",
              "Brings back the browser's diagnostics panel, which lives outside the app.", ap);
        y += feature(fx, y, fw, "oculto",
              "YELLOW · free",
              "It does nothing on either. And if your remote has no colour row, nothing here depends on it.", ap);
        break;
      default:
        y += feature(fx, y, fw, "check",
              "webOS 4",
              "This project's reference set: a 2019 C9, 60 frames per second on the home screen.", ap);
        y += feature(fx, y, fw, "play",
              "webOS 5 and newer",
              "LG dropped libAcbAPI in 5 and the app moved to SDL's exported window. It runs on 2024 sets too.", ap);
        // SAME ICON as webOS 5, because now it is the SAME degree of certainty.
        // While this line said "experimental" it used the "hidden"
        // icon, the same as the YELLOW that does nothing — with "relatado" in the
        // title that icon would come to contradict the text.
        y += feature(fx, y, fw, "play",
              "webOS 3",
              "It has its own package, from the webos3 branch — not the same file. Those TVs have no H.265 and no HDR.", ap);
        y += feature(fx, y, fw, "aspecto",
              "Samsung Tizen",
              "The same app as WebAssembly, with video through AVPlay. No HDR or Dolby badge, and no zoom that crops the black bars.", ap);
        break;
    } }

  // --- footer: where I am and what the key does ------------------------------
  points(N11_TXT_X, N11_Y + dy + N11_H - 104.0f, a);
  { const char *hint = page < N11_PAGES - 1
        ? "OK or → to continue · Back closes"
        : "OK to start";
    TxtLine t = txt_line_cut(TXT_CAPTION2, i18n(hint),
                                 140, 144, 154, 255, N11_TXT_W);
    txt_draw_alpha(t, N11_TXT_X, N11_Y + dy + N11_H - 62.0f, a * 0.85f); }

  gfx_no_crop();
}
