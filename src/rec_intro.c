// First-time card for SOCIAL — three pages, one per new feature.
//
// WHY IT EXISTS: recommending a title to a friend is not just one more button,
// it is a new way of using the app — and it is born HIDDEN in three different
// places (the Social tab behind the BLUE key, the little paper plane on the
// title page, the poster menu) and, worse, it starts EMPTY: with no contact the
// tab has nothing to show and the feature looks broken. The owner asked for "um
// modal explicando as novas funcionalidades, todos bem diagramados e com
// imagens" (a modal explaining the new features, all well laid out and with
// images).
//
// SIBLING of whatsnew.c and pip_intro.c: same anatomy (central card over the
// home, figure on the left, features on the right, marker file in the data
// folder). What changes is that here there are THREE PAGES, because they are
// three distinct features and stacking twelve lines on one card would give a
// brochure, not an explanation. Left/right move, the three dots say where the
// person is, and Back closes at any point — nobody is forced to read to the end.
//
// OK ADVANCES, and doesn't close as in the ONE-page siblings. On a three-page
// card an OK that closes is a trap: the controller's most natural gesture would
// erase two screens that the person would never see existed. On the LAST page
// it closes, and the footer says which of the two it is at each moment.
//
// THE MARK IS PER CONTENT, not per version (the same rule as whatsnew.c):
// "recintro-social.txt" covers THIS round. The next novelty gets its own file
// and its own card.
//
// THE FIGURES ARE NOT IMAGES. There is no SVG renderer in this app (see gfx.h),
// so each page draws a MINIATURE of the real screen with the same primitives,
// in the same proportions: the BLUE key panel comes out at 0.62 of saved_panel.c's
// 776x1032, the circular buttons come out in detail.c's glyph/circle proportion,
// and the six code boxes come out in rec_send.c's shape. The LABELS inside the
// miniatures are the i18n keys those screens already use ("SALVOS", "SOCIAL",
// "Recomendar a um amigo"), and not new text — so the figure can't diverge from
// the screen in another language.
//
// WITHOUT NUVIO_REC_URL THE CARD DOESN'T EXIST. Announcing a feature that isn't
// in that package is worse than silence: recommend_active() decides, here and in
// saved_panel.c, and the two surfaces disappear together.
#include "rec_intro.h"
#include "recommend.h"
#include "data.h"
#include "settings.h"
#include "gfx.h"
#include "text.h"
#include "anim.h"
#include "layout.h"
#include "lang.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RI_FILE "recintro-social.txt"

// Same geometry as whatsnew.c and pip_intro.c — the family of announcements
// is recognizable from afar, and whoever has seen one knows where to look in
// this one.
#define RI_W        1440.0f
#define RI_H         800.0f
#define RI_X        ((NV_SCREEN_W - RI_W) * 0.5f)
#define RI_Y        ((NV_SCREEN_H - RI_H) * 0.5f)
#define RI_PAD        64.0f
#define RI_FIG_W     560.0f
#define RI_TXT_X     (RI_X + RI_PAD + RI_FIG_W + 56.0f)
#define RI_TXT_W     (RI_X + RI_W - RI_PAD - RI_TXT_X)
#define RI_FEAT_H    124.0f
#define RI_FEAT_ICO   64.0f
#define RI_OPEN_MS  280.0f
#define RI_CLOSE_MS 160.0f
#define RI_PAGE_MS    170.0f
#define RI_PAGES       3

static int   is_open, decided, page, direction;
static float entry, step = 1.0f;

int rec_intro_is_open(void) { return is_open; }

// Writes the mark. Without a writable folder this is a no-op and the card comes
// back on the next startup; it is honest, and data.c already said in the log
// why there is no folder. Same choice as whatsnew.c and log.c.
static void markWatched(void) { data_write(RI_FILE, "1\n"); }

void rec_intro_first_turn(void) {
  char *s;
  if (decided) return;
  decided = 1;
  // THE PACKAGE WITHOUT THE SERVICE ANNOUNCES NOTHING, and doesn't even write a
  // mark: if the owner later publishes a package WITH NUVIO_REC_URL, the card
  // still has to appear on that TV.
  if (!recommend_active()) { decided = 0; return; }
  s = data_read(RI_FILE);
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
  if (new2 < 0 || new2 >= RI_PAGES) return;
  page = new2;
  direction = d;
  step = 0.0f;
}

void rec_intro_event(const SDL_Event *e) {
  SDL_Keycode k;
  if (!is_open || e->type != SDL_KEYDOWN) return;
  k = e->key.keysym.sym;
  if (k == SDLK_LEFT)  { go(-1); return; }
  if (k == SDLK_RIGHT) { go(+1); return; }
  // OK ADVANCES UNTIL THE LAST, and there it closes. See the note at the top.
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) {
    if (page < RI_PAGES - 1) go(+1);
    else close_();
    return;
  }
  if (k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE ||
      k == SDLK_DELETE || e->key.keysym.scancode == NV_SCANCODE_BACK) {
    close_();
    return;
  }
  // UP/DOWN are swallowed: there is nothing to focus, and leaking the key to the
  // home would move its focus underneath the card. Same rule as whatsnew.c.
}

void rec_intro_update(float dt, Uint32 now) {
  (void)now;
  if (step < 1.0f) step = anim_ramp(step, 1.0f, dt, RI_PAGE_MS);
  if (!is_open && entry < 0.002f) { entry = 0.0f; return; }
  entry = anim_ramp(entry, is_open ? 1.0f : 0.0f, dt,
                       is_open ? RI_OPEN_MS : RI_CLOSE_MS);
}

// --- FIGURE 1: the BLUE key panel on the Social tab --------------------------
//
// SINGLE SCALE, 0.62, applied to ALL of saved_panel.c's measures (SP_W 776,
// SP_H 1032, SP_PAD 44, SP_TABS_Y +56, SP_TABS_H 52, SP_LIST_Y 200,
// SP_POSTER_W/H 92x138, SP_STEP 160). Scaling each piece "by eye" would be
// drawing ANOTHER screen with the same name. The height is the only thing CUT:
// 410 instead of the full 640, because what matters are the tabs and three rows.
static void figPanel(float x, float y, float a) {
  const float e = 0.62f;
  const float pw = 776.0f * e, ph = 410.0f, pad = 44.0f * e;
  float px = x + (RI_FIG_W - pw) * 0.5f;
  float ar, ag, ab, tx, ty, th, ly;
  int i;
  GfxRect p = { px, y, pw, ph };
  settings_accent(&ar, &ag, &ab);

  gfx_color(p, 0.036f, 0.075f, 0.078f, 0.088f, a);
  gfx_rect(p, 0, GFX_RING, 0, 2.0f / pw, 0, 0.036f, 0.32f, 0.34f, 0.40f,
           a * 0.7f);

  // --- linha de abas ---------------------------------------------------------
  tx = px + pad;
  ty = y + 56.0f * e;
  th = 52.0f * e;
  for (i = 0; i < 2; i++) {
    int active = (i == 1);                       // a foto mostra SOCIAL aberta
    int color = active ? 20 : 176;
    TxtLine t = txt_line(TXT_MINI, i18n(i == 0 ? "SAVED" : "SOCIAL"),
                           color, color, color, 255);
    GfxRect pil = { tx, ty, t.w + 44.0f * e, th };
    // The open tab IS focused: filled in the highlight color with dark text, as
    // the real tab row (saved_panel.c) has drawn since 16/09/2026 — see
    // NV_COR_FOCO in layout.h.
    if (active) gfx_color(pil, NV_RADIUS_PILL, ar, ag, ab, a);
    else       gfx_color(pil, NV_RADIUS_PILL, 1.0f, 1.0f, 1.0f, 0.04f * a);
    txt_draw_alpha(t, pil.x + 22.0f * e, ty + (th - (float)t.h) * 0.5f, a);
    tx += pil.w + 14.0f * e;
  }

  // --- tres linhas da lista --------------------------------------------------
  ly = y + 176.0f * e;
  for (i = 0; i < 3; i++) {
    float ry = ly + (float)i * 160.0f * e;
    float cw = 92.0f * e, ch = 138.0f * e;
    float lx = px + pad, ltx = px + 164.0f * e;
    float ltw = pw - pad - 164.0f * e;
    if (i == 0) {
      // Focus ring on the first row, in the THEME COLOR — that is how the focused
      // row appears in the real panel (saved_panel.c:drawRecLine).
      GfxRect ring = { lx - 7.0f, ry - 6.0f, pw - pad * 2.0f + 14.0f, ch + 12.0f };
      gfx_color(ring, 0.10f, 0.112f, 0.116f, 0.132f, a);
      gfx_rect(ring, 0, GFX_RING, 0, 2.5f / ring.h, 0, 0.10f, ar, ag, ab, a);
    }
    // Poster: skeleton rectangle, like the real row without a texture.
    // LIGHTER THAN THE FOCUS RING'S FILL (0.112): in the first version both
    // measured 0.16 and the focused row's poster VANISHED inside the focus itself
    // — only the capture showed it. Same family as the white ring over a light
    // pill that this feature has already paid for once. In the real panel there
    // is no clash because there the poster is an IMAGE.
    gfx_color((GfxRect){ lx, ry, cw, ch }, 0.08f, 0.175f, 0.180f, 0.205f, a);
    // Title is "who sent it · how long ago": bars, and not fake text.
    gfx_color((GfxRect){ ltx, ry + 4.0f, ltw * (0.86f - 0.16f * (float)i), 13.0f },
            0.5f, 0.52f, 0.54f, 0.60f, a * 0.95f);
    gfx_color((GfxRect){ ltx, ry + 30.0f, ltw * (0.50f - 0.08f * (float)i), 9.0f },
            0.5f, 0.32f, 0.34f, 0.39f, a * 0.9f);
    // THE PHRASE IS REAL TEXT, and the key already exists: it is one of the six
    // templates of recommend.c, so in English the figure changes along with the
    // screen.
    if (i == 0) {
      char buf[96];
      snprintf(buf, sizeof buf, "\xe2\x80\x9c%s\xe2\x80\x9d",
               i18n("Trust me"));
      { TxtLine t = txt_line_cut(TXT_MINI, buf, 214, 218, 228, 255, ltw);
        txt_draw_alpha(t, ltx, ry + 52.0f, a * 0.95f); }
    } else {
      gfx_color((GfxRect){ ltx, ry + 56.0f, ltw * (0.42f + 0.10f * (float)i), 9.0f },
              0.5f, 0.42f, 0.44f, 0.50f, a * 0.85f);
    }
    // "Not yet read" dot on the first two.
    if (i < 2)
      gfx_color((GfxRect){ ltx - 20.0f, ry + 6.0f, 9.0f, 9.0f },
              0.5f, 0.42f, 0.72f, 0.98f, a);
  }

  // --- legend: the two signals the page cites --------------------------------
  //
  // THE GREEN BADGE LIVES HERE, and not on the miniature's tab, because in the
  // real panel it only appears on the CLOSED tab (saved_panel.c: `!ativa &&
  // novas > 0`) — drawing it on an open tab would be inventing a state that the
  // screen never shows. In the legend it says the same thing without lying in
  // the figure.
  { float ry = y + ph + 22.0f, bx = px;
    GfxRect badge = { bx, ry - 2.0f, 30.0f, 30.0f };
    TxtLine n = txt_line(TXT_MINI, "2", 12, 26, 16, 255);
    gfx_color(badge, 0.5f, 0.400f, 0.733f, 0.416f, a);
    txt_draw_alpha(n, badge.x + (badge.w - (float)n.w) * 0.5f,
                       badge.y + (badge.h - (float)n.h) * 0.5f, a);
    { TxtLine t = txt_line(TXT_CAPTION2, i18n("not opened yet"),
                             176, 180, 190, 255);
      txt_draw_alpha(t, bx + 40.0f, ry, a * 0.85f); }
    bx += 40.0f + 150.0f;
    gfx_color((GfxRect){ bx, ry + 8.0f, 12.0f, 12.0f }, 0.5f,
            0.42f, 0.72f, 0.98f, a);
    { TxtLine t = txt_line(TXT_CAPTION2, i18n("unread"),
                             176, 180, 190, 255);
      txt_draw_alpha(t, bx + 24.0f, ry, a * 0.85f); } }
}

// --- FIGURE 2: the two doors of sending --------------------------------------
//
// On top the button row of the title page (detail.c), with the paper plane's
// circle in FOCUS — and it is the focus from there: the button GROWS and
// inverts the color, with no ring at all (NV_DETW2_FOCO_*). Below, the poster
// with the context menu, on the only row that matters. They are the two paths
// that open the same modal.
static void figSend(float x, float y, float a) {
  static const char *ICO[4] = { "mais", "naovisto", "fontes", "recomendar" };
  float bx, by;
  int i;
  GfxRect screen = { x, y, RI_FIG_W, 186.0f };

  gfx_color(screen, 0.075f, 0.105f, 0.108f, 0.122f, a);
  gfx_color((GfxRect){ x + 24.0f, y + 26.0f, 214.0f, 18.0f }, 0.5f,
          0.55f, 0.57f, 0.63f, a * 0.95f);
  gfx_color((GfxRect){ x + 24.0f, y + 58.0f, 300.0f, 10.0f }, 0.5f,
          0.30f, 0.31f, 0.36f, a * 0.9f);
  // Primary pill: white in both states, as on the device.
  gfx_color((GfxRect){ x + 24.0f, y + 98.0f, 150.0f, 50.0f }, NV_RADIUS_PILL,
          0.96f, 0.96f, 0.97f, a);

  bx = x + 206.0f;
  by = y + 98.0f;
  for (i = 0; i < 4; i++) {
    int focus = (i == 3);
    float d = focus ? 62.0f : 50.0f;
    float cx = bx + (float)i * 72.0f + 25.0f, cy = by + 25.0f;
    GfxRect c = { cx - d * 0.5f, cy - d * 0.5f, d, d };
    float fr = 0.133f, fg = 0.133f, fb = 0.133f, ic = 1.0f;
    float g   = d * 0.333f;                // proporcao MEDIDA no aparelho
    GfxRect ig = { cx - g * 0.5f, cy - g * 0.5f, g, g };
    if (focus) ic = settings_accent_ink(&fr, &fg, &fb);   // como detail.c
    gfx_color(c, NV_RADIUS_PILL, fr, fg, fb, a);
    gfx_icon(ig, ICO[i], ic, ic, ic, a);
  }

  // --- the other path: hold OK on the poster --------------------------------
  { float y2 = y + 218.0f;
    GfxRect poster = { x + 24.0f, y2, 108.0f, 162.0f };
    GfxRect menu   = { x + 156.0f, y2, 380.0f, 200.0f };
    gfx_color(poster, 0.08f, 0.16f, 0.165f, 0.19f, a);
    gfx_color(menu, 0.07f, 0.115f, 0.118f, 0.132f, a);
    for (i = 0; i < 4; i++) {
      GfxRect l = { menu.x + 16.0f, menu.y + 12.0f + (float)i * 45.0f,
                    348.0f, 40.0f };
      if (i == 3) {
        // INVERTED FOCUS IN A STEP, like the real menu: light background and dark
        // text. The key already exists (ctxmenu.c uses it), so the figure
        // follows the screen's language.
        TxtLine t = txt_line_cut(TXT_MINI, i18n("Recommend to a friend"),
                                     17, 17, 17, 255, l.w - 32.0f);
        gfx_color(l, 12.0f / l.h, 0.961f, 0.961f, 0.961f, a);
        txt_draw_alpha(t, l.x + 16.0f, l.y + (l.h - (float)t.h) * 0.5f, a);
      } else {
        gfx_color(l, 12.0f / l.h, 0.176f, 0.180f, 0.196f, a);
        gfx_color((GfxRect){ l.x + 16.0f, l.y + 15.0f,
                           l.w * (0.52f - 0.10f * (float)i), 10.0f },
                0.5f, 0.42f, 0.44f, 0.50f, a * 0.9f);
      }
    } }
}

// --- FIGURE 3: the code and the two doors of "add friend" --------------------
//
// The six boxes come out in rec_send.c's shape (RE_COD_W/H 96x116, gap 14),
// reduced to fit the column. gfx_color's RADIUS IS A FRACTION OF THE HEIGHT, and
// not pixels — the same stone that the first version of that screen tripped on.
static void figCode(float x, float y, float a) {
  static const char COD[7] = "k7m2xq";
  const float bw = 68.0f, bh = 82.0f, will = 10.0f;
  float total = bw * 6.0f + will * 5.0f;
  float cx = x + (RI_FIG_W - total) * 0.5f, i;
  GfxRect card = { x, y, RI_FIG_W, 168.0f };
  int k;

  gfx_color(card, 16.0f / card.h, 0.105f, 0.108f, 0.122f, a);
  i = y + (card.h - bh) * 0.5f;
  for (k = 0; k < 6; k++) {
    GfxRect b = { cx + (float)k * (bw + will), i, bw, bh };
    char ch[2];
    TxtLine t;
    gfx_color(b, 12.0f / bh, 1.0f, 1.0f, 1.0f, 0.10f * a);
    ch[0] = COD[k]; ch[1] = 0;
    t = txt_line(TXT_HEADLINE, ch, 246, 248, 255, 255);
    txt_draw_alpha(t, b.x + (b.w - (float)t.w) * 0.5f,
                       b.y + (b.h - (float)t.h) * 0.5f, a);
  }

  // The two rows of the "Adicionar um amigo" (Add a friend) screen, with the same
  // inverted focus in a step as rec_send.c. The two labels are the keys from
  // there.
  for (k = 0; k < 2; k++) {
    GfxRect l = { x + 40.0f, y + 204.0f + (float)k * 68.0f,
                  RI_FIG_W - 80.0f, 56.0f };
    int focus = (k == 0);
    float fr = 0.176f, fg = 0.176f, fb = 0.176f;
    int color = 240;
    if (focus) color = (int)(settings_accent_ink(&fr, &fg, &fb) * 255.0f + 0.5f);
    TxtLine t = txt_line_cut(TXT_CAPTION2,
        i18n(k == 0 ? "Look for Trakt friends now"
                    : "Type a friend's code"),
        color, color, color, 255, l.w - 60.0f);
    gfx_color(l, 14.0f / l.h, fr, fg, fb, a);
    txt_draw_alpha(t, l.x + 30.0f, l.y + (l.h - (float)t.h) * 0.5f, a);
  }
}

// A feature row: icon in a disc + title + description of up to 2 lines.
// Same design and same measures as whatsnew.c and pip_intro.c.
static float feature(float x, float y, float w, const char *icon,
                     const char *ttl, const char *desc, float a) {
  gfx_color((GfxRect){ x, y + 6.0f, RI_FEAT_ICO, RI_FEAT_ICO },
          0.5f, 0.13f, 0.15f, 0.19f, a);
  gfx_icon((GfxRect){ x + 15.0f, y + 21.0f, 34.0f, 34.0f },
            icon, 0.62f, 0.80f, 0.96f, a);
  { TxtLine t = txt_line_cut(TXT_CALLOUT, i18n(ttl), 246, 247, 252, 255,
                                 w - RI_FEAT_ICO - 20.0f);
    txt_draw_alpha(t, x + RI_FEAT_ICO + 20.0f, y + 4.0f, a); }
  { float h = txt_block(TXT_CAPTION, i18n(desc), 176, 180, 190,
                        x + RI_FEAT_ICO + 20.0f, y + 40.0f,
                        w - RI_FEAT_ICO - 20.0f, 27.0f, a * 0.95f, 2);
    return h > RI_FEAT_H - 40.0f ? h + 40.0f : RI_FEAT_H; }
}

// The three dots. The active one is BIGGER and comes out in the theme color; the
// others are gray — never a hardcoded white, which is the defect that has
// already been fixed in other places in this app.
static void points(float x, float y, float a) {
  float ar, ag, ab;
  int i;
  settings_accent(&ar, &ag, &ab);
  for (i = 0; i < RI_PAGES; i++) {
    float d = (i == page) ? 16.0f : 11.0f;
    GfxRect p = { x + (float)i * 30.0f + (16.0f - d) * 0.5f,
                  y + (16.0f - d) * 0.5f, d, d };
    if (i == page) gfx_color(p, 0.5f, ar, ag, ab, a);
    else             gfx_color(p, 0.5f, 0.34f, 0.35f, 0.40f, a * 0.9f);
  }
}

void rec_intro_draw(Uint32 now) {
  float a = anim_smooth(entry), dy, y, ap, dx;
  (void)now;
  if (entry < 0.002f) return;

  gfx_color((GfxRect){ 0, 0, NV_SCREEN_W, NV_SCREEN_H }, 0.0f, 0, 0, 0,
          0.72f * entry);

  dy = (1.0f - a) * 36.0f;
  { GfxRect p = { RI_X, RI_Y + dy, RI_W, RI_H };
    gfx_color(p, 0.030f, 0.075f, 0.078f, 0.088f, 0.98f * a); }
  gfx_crop(RI_X, RI_Y + dy, RI_W, RI_H);

  // THE PAGE CHANGE IS A SHORT SLIDE, in the direction of the key: without it the
  // three pages look like the SAME screen flashing different text, and the
  // person loses the sense that they moved. The card and the footer stay still;
  // only the content moves.
  { float s = anim_smooth(step);
    dx = (1.0f - s) * 44.0f * (float)(direction >= 0 ? 1 : -1);
    ap = a * (0.30f + 0.70f * s); }

  // --- coluna da figura ------------------------------------------------------
  { float fx = RI_X + RI_PAD + dx;
    const char *title_text = page == 0 ? "The Social tab"
                       : page == 1 ? "Recommend a title"
                                     : "Add a friend";
    { TxtLine t = txt_line(TXT_CAPTION2, i18n("NEW IN NUVIO"),
                             150, 154, 165, 255);
      txt_draw_alpha(t, fx, RI_Y + dy + 64.0f, ap * 0.92f); }
    { TxtLine t = txt_line_cut(TXT_TITLE3, i18n(title_text),
                                   246, 247, 252, 255, RI_FIG_W);
      txt_draw_alpha(t, fx, RI_Y + dy + 96.0f, ap); }
    if      (page == 0) figPanel(fx, RI_Y + dy + 176.0f, ap);
    else if (page == 1) figSend(fx, RI_Y + dy + 192.0f, ap);
    else                  figCode(fx, RI_Y + dy + 230.0f, ap);
  }

  // --- coluna de recursos ----------------------------------------------------
  y = RI_Y + dy + 96.0f;
  if (page == 0) {
    y += feature(RI_TXT_X + dx, y, RI_TXT_W, "menu_library",
          "It lives on the BLUE key",
          "The Saved panel now has a second tab, Social — that is where what your friends send you shows up.", ap);
    y += feature(RI_TXT_X + dx, y, RI_TXT_W, "recomendar",
          "Who sent it, and what they said",
          "Every row shows the poster, who sent it, how long ago, and the line they picked.", ap);
    y += feature(RI_TXT_X + dx, y, RI_TXT_W, "play",
          "OK opens the title",
          "From the list you go straight to the movie or show page, with no searching again.", ap);
    y += feature(RI_TXT_X + dx, y, RI_TXT_W, "avancar",
          "It arrives without you asking",
          "The app checks on launch and every minute. The green number on the tab counts what you have not read.", ap);
  } else if (page == 1) {
    y += feature(RI_TXT_X + dx, y, RI_TXT_W, "recomendar",
          "A button on the title page",
          "Next to play, the paper plane button sends that movie or show to a friend.", ap);
    y += feature(RI_TXT_X + dx, y, RI_TXT_W, "mais",
          "Or straight from the poster",
          "Hold OK on any poster and pick \"Recommend to a friend\" in the menu that opens.", ap);
    y += feature(RI_TXT_X + dx, y, RI_TXT_W, "avancar",
          "Pick the friend, then the line",
          "Two short screens: your contact list and six ready lines, from \"Trust me\" to \"I finished it, your turn\".", ap);
    y += feature(RI_TXT_X + dx, y, RI_TXT_W, "visto",
          "He gets it within a minute",
          "With the app open, the notice reaches his TV within a minute; closed, as soon as he opens it.", ap);
  } else {
    y += feature(RI_TXT_X + dx, y, RI_TXT_W, "menu_profile",
          "Your code is six characters long",
          "Letters and digits only, no symbols — you can read it out over the phone. It lives in the Social tab.", ap);
    y += feature(RI_TXT_X + dx, y, RI_TXT_W, "mais",
          "One code, and you both become contacts",
          "Whoever types yours joins your list, and you join theirs. Neither of you has to do it twice.", ap);
    y += feature(RI_TXT_X + dx, y, RI_TXT_W, "menu_search",
          "Trakt friends join on their own",
          "People you follow on Trakt become contacts automatically — but only once they install the app too.", ap);
    y += feature(RI_TXT_X + dx, y, RI_TXT_W, "oculto",
          "You can undo it",
          "Removing a friend deletes the link on both sides, along with whatever he sent that you have not read.", ap);
  }

  // --- footer: where I am and what the key does -----------------------------
  points(RI_TXT_X, RI_Y + dy + RI_H - 104.0f, a);
  { const char *hint = page < RI_PAGES - 1
        ? "OK or → to continue · Back closes"
        : "OK to start";
    TxtLine t = txt_line_cut(TXT_CAPTION2, i18n(hint),
                                 140, 144, 154, 255, RI_TXT_W);
    txt_draw_alpha(t, RI_TXT_X, RI_Y + dy + RI_H - 62.0f, a * 0.85f); }

  gfx_no_crop();
}
