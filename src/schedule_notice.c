#include "schedule_notice.h"
#include "schedule.h"
#include "schedule_ui.h"
#include "gfx.h"
#include "buttons.h"
#include "text.h"
#include "tex_cache.h"
#include "anim.h"
#include "layout.h"
#include "settings.h"
#include "lang.h"
#include <stdio.h>
#include <string.h>

// Measurements of the update card, which is this one's sibling: same width, same
// entrance, same footer. Two cards with different geometry on the same home
// read as two apps.
#define AV_MAX      4
#define AV_W      820.0f
#define AV_PAD     48.0f
#define AV_LINE  118.0f
// THE EPISODE SYNOPSIS, when the cache has it. It came in with the Agenda timeline, with the same
// argument: it was already inside the /tv/<id> that schedule.c downloads and was
// being thrown away. Here it matters more than there — this card appears only once per
// episode and the question it left unanswered was "premiered what, about what".
// Two lines: a third is text nobody reads on a card that
// closes with an OK.
#define AV_SIN_LD   30.0f
#define AV_SIN_H   (AV_SIN_LD * 2.0f + 6.0f)
#define AV_POSTER  72.0f
// HEADER HEIGHT, and it is ONE constant used in both places — the
// card height and the top of the first row. They were separate (208 in the
// drawing, 208 in the calculation) and the alarm clock, by pushing the title down,
// made the supporting sentence land on top of the first poster. One constant only.
#define AV_CAB    292.0f
#define AV_OPEN_MS  230.0f
#define AV_CLOSE_MS 150.0f

static int   is_open;
static float entry;
static AgItem items[AV_MAX];
static int    n;

static float heightItem(int i) {
  return AV_LINE + (items[i].synopsis[0] ? AV_SIN_H : 0.0f);
}

static float heightCard(void) {
  float h = AV_CAB + 108.0f;
  int i;
  for (i = 0; i < n; i++) h += heightItem(i);
  return h;
}

void schedule_notice_show_if_any(void) {
  const AgItem *due[AV_MAX];
  int q, i;
  if (is_open) return;
  schedule_start();
  schedule_build();
  q = schedule_due(due, AV_MAX);
  if (q <= 0) return;
  for (i = 0; i < q; i++) items[i] = *due[i];
  n = q;
  is_open = 1;
}

int schedule_notice_is_open(void) { return is_open; }

// Closing MARKS, and that is why closing is the only way out. The mark is per episode: if
// TMDB announces another date for the same series, schedule_register resets
// the notified flag and the card comes back — once, for the new episode.
static void close_(void) {
  int i;
  for (i = 0; i < n; i++) schedule_mark_notified(items[i].imdb);
  is_open = 0;
}

void schedule_notice_event(const SDL_Event *e) {
  SDL_Keycode k;
  if (!is_open || e->type != SDL_KEYDOWN) return;
  k = e->key.keysym.sym;
  if (k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE ||
      k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) close_();
}

void schedule_notice_update(float dt, Uint32 now) {
  (void)now;
  if (!is_open && entry < 0.002f) { entry = 0.0f; return; }
  entry = anim_ramp(entry, is_open ? 1.0f : 0.0f, dt,
                       is_open ? AV_OPEN_MS : AV_CLOSE_MS);
}

void schedule_notice_draw(Uint32 now) {
  float a = anim_smooth(entry), dy, x, y, h;
  int i;
  if (entry < 0.002f) return;

  h = heightCard();
  dy = (1.0f - a) * 36.0f;
  x = (NV_SCREEN_W - AV_W) * 0.5f;
  y = (NV_SCREEN_H - h) * 0.5f + dy;

  gfx_color((GfxRect){ 0, 0, NV_SCREEN_W, NV_SCREEN_H }, 0.0f, 0, 0, 0, 0.72f * entry);
  { GfxRect c = { x, y, AV_W, h };
    // FLOATING CARD in the "new look" (menu.c, 21/09/2026): the gfx_color radius
    // is a FRACTION OF THE SHORTER SIDE — 28 px over it —, translucent background and ONE
    // diffuse light in the accent colour entering from the top-left corner, pinned
    // to the card's corners (GFX_LIGHT; with the scissor the corner came out square).
    float ar, ag, ab, smaller = h < AV_W ? h : AV_W;
    settings_accent(&ar, &ag, &ab);
    gfx_color(c, 28.0f / smaller, 0.055f, 0.058f, 0.068f, 0.94f * a);
    gfx_light_corner(c, 28.0f / smaller, AV_W * 0.05f, -AV_W * 0.15f, AV_W * 0.5f, ar, ag, ab, 0.22f * a);
    gfx_crop(x, y, AV_W, h); }

  { float tx = x + AV_PAD, ty = y + 44.0f;
    // THE ALARM CLOCK opens the card, with the same drawing and the same animation as the
    // Agenda screen and the hero button: it is by it that the owner recognises which
    // card this is before reading a word.
    // GREEN, as everywhere this app talks about a reminder that is ON — and this
    // card only exists because a reminder was on. On the dark surface of the
    // card the full emerald is used; see schedule_ui_color_reminder.
    { GfxRect ic = { tx, ty, 56.0f, 56.0f };
      float cr, cg, cb;
      schedule_ui_color_reminder(1, 0, &cr, &cg, &cb);
      schedule_ui_alarm(ic, 1, cr, cg, cb, a, now, 0); }
    { TxtLine t = txt_line(TXT_CAPTION2, i18n("REMINDER"), 150, 154, 165, 255);
      txt_draw_alpha(t, tx + 74.0f, ty + 12.0f, a * 0.92f); }
    ty += 74.0f;
    { const char *ttl = n == 1 ? i18n("Premiered today") : i18n("Premiered today");
      TxtLine t = txt_line(TXT_TITLE1, ttl, 246, 247, 252, 255);
      txt_draw_alpha(t, tx, ty, a); ty += (float)t.h + 8.0f; }
    // THE SENTENCE THAT TELLS THE TRUTH ABOUT THE MECHANISM. Without it the card could be
    // read as "the TV notified me", and the TV notified nothing: it appeared because the
    // app was opened. Saying so once, in the place where the doubt arises.
    { TxtLine t = txt_line(TXT_CAPTION,
        i18n("You asked to be reminded about these episodes."),
        176, 180, 190, 255);
      txt_draw_alpha(t, tx, ty, a * 0.9f); }

    ty = y + AV_CAB;
    for (i = 0; i < n; i++) {
      const AgItem *it = &items[i];
      GfxRect cz = { tx, ty + (AV_LINE - AV_POSTER * 1.5f) * 0.5f,
                     AV_POSTER, AV_POSTER * 1.5f };
      GLuint tex = it->poster[0] ? tex_get_larg(it->poster, AV_POSTER) : 0;
      float px = tx + AV_POSTER + 24.0f;
      char line[220];
      if (tex) {
        gfx_tex_aspect_current = 1.0f / 1.5f;
        gfx_rect(cz, tex, GFX_CARD, 0, 0, 0, 0.14f, 0, 0, 0, a);
      } else gfx_color(cz, 0.14f, 0.18f, 0.19f, 0.21f, a);
      { TxtLine t = txt_line_cut(TXT_HEADLINE,
          it->title_text[0] ? it->title_text : i18n("TV Show"), 246, 247, 252, 255,
          AV_W - (px - x) - AV_PAD);
        txt_draw_alpha(t, px, ty + 26.0f, a); }
      line[0] = 0;
      if (it->season > 0 && it->episode2 > 0) {
        if (it->nameEp[0])
          snprintf(line, sizeof line, i18n("S%dE%d · %s"),
                   it->season, it->episode2, it->nameEp);
        else
          snprintf(line, sizeof line, i18n("S%dE%d"), it->season, it->episode2);
      }
      if (line[0]) {
        float ar, ag, ab;
        settings_accent(&ar, &ag, &ab);
        TxtLine t = txt_line_cut(TXT_CAPTION, line,
                                     (int)(ar * 255.0f + 0.5f),
                                     (int)(ag * 255.0f + 0.5f),
                                     (int)(ab * 255.0f + 0.5f), 255,
                                     AV_W - (px - x) - AV_PAD);
        txt_draw_alpha(t, px, ty + 68.0f, a);
      }
      // The synopsis starts ALIGNED WITH THE TITLE, and not under the poster: the poster is
      // a column of its own, and text running beneath it undoes the only
      // structure this card has.
      if (it->synopsis[0])
        schedule_ui_synopsis(TXT_CAPTION, it->synopsis, px, ty + AV_LINE - 8.0f,
                         AV_W - (px - x) - AV_PAD, AV_SIN_LD, 2,
                         168, 172, 182, a * 0.92f);
      ty += heightItem(i);
    }

    // A single button, always in focus: there is no choice to make here. A light pill
    // with dark text, this app's modal vocabulary.
    // THE TABLE PILL (buttons.h), primary and in focus: 72 px, accent colour,
    // rule ink and diffuse glow.
    { const char *rot = i18n("Got it");
      GfxRect b = { tx, y + h - 32.0f - BUTTON_H_PRIMARY, button_width(rot, NULL, 1), BUTTON_H_PRIMARY };
      button_pill(b, rot, NULL, 1.0f, 1, 0, a); }
    { TxtLine t = txt_line(TXT_CAPTION2, i18n("See everything in Schedule"),
                             150, 154, 165, 255);
      txt_draw_alpha(t, x + AV_W - AV_PAD - (float)t.w, y + h - 72.0f,
                         a * 0.85f); } }
  gfx_no_crop();
}
