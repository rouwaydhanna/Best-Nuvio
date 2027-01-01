// See title_stage.h.
#include "title_stage.h"
#include "about.h"
#include "missing_art.h"
#include "badges.h"
#include "hero_art.h"
#include "imdb_ep.h"
#include "live_color.h"
#include "settings.h"
#include "text.h"

#define TS_REST_MS 110          // the picture follows a focus that stopped
#define TS_WAIT_MS 650          // and is not waited for longer than this
#define TS_COPY_MS 200.0f

void title_says(const CatItem *ci, const char *imdb, const char *kind, const char *meta, StageSays *s) {
  snprintf(s->genre, sizeof s->genre, "%s", ci ? ci->genre_name : "");
  snprintf(s->meta, sizeof s->meta, "%s", ci && ci->meta[0] ? ci->meta : meta ? meta : "");
  snprintf(s->synopsis, sizeof s->synopsis, "%.599s", ci ? ci->synopsis : "");
  s->rating = ci && badge_imdb_visible() ? imdb_ep_rating_item(ci) : 0;
  if (!s->synopsis[0] || !strstr(s->genre, "\xc2\xb7") || !about_minutes(s->meta)) {
    static CatItem full;                 // the same words as anywhere else in the app
    if (ci) full = *ci;
    else {
      memset(&full, 0, sizeof full);
      snprintf(full.imdb, sizeof full.imdb, "%s", imdb);
      snprintf(full.kind, sizeof full.kind, "%s", kind);
    }
    snprintf(full.meta, sizeof full.meta, "%s", s->meta);
    if (!s->synopsis[0]) about_ask(imdb, kind, 1, 1);
    if (about_fill(&full)) {
      snprintf(s->genre, sizeof s->genre, "%s", full.genre_name);
      snprintf(s->meta, sizeof s->meta, "%s", full.meta);
      snprintf(s->synopsis, sizeof s->synopsis, "%.599s", full.synopsis);
      if (!s->rating && badge_imdb_visible()) s->rating = full.rating;
    }
  }
}

void title_stage_reset(TitleStage *t) { memset(t, 0, sizeof *t); }

void title_stage_step(TitleStage *t, const CatItem *ci, const char *why, Uint32 now) {
  static StageSays want;
  const char *u;
  int ready;
  if (strcmp(t->rest, ci ? ci->imdb : "")) {
    snprintf(t->rest, sizeof t->rest, "%s", ci ? ci->imdb : "");
    t->restSince = now;
  }
  if (t->has && now - t->restSince < TS_REST_MS) return;
  memset(&want, 0, sizeof want);
  if (ci) {
    snprintf(want.id, sizeof want.id, "%s", ci->imdb);
    snprintf(want.name, sizeof want.name, "%s", ci->title_text);
    snprintf(want.why, sizeof want.why, "%s", why ? why : "");
    u = hero_art_url_highlight(ci, settings_hero_source(), settings_hero_art_different());
    snprintf(want.art, sizeof want.art, "%s", u ? u : "");
    u = hero_art_logo_session_observe(ci);
    snprintf(want.logo, sizeof want.logo, "%s", u ? u : "");
    title_says(ci, ci->imdb, ci->kind, ci->meta, &want);
    art_hue(ci->title_text, &want.r, &want.g, &want.b);
  }
  if (t->has && !memcmp(&want, &t->now_, sizeof want)) return;
  ready = !want.art[0] || tex_failed(want.art) || tex_get_hero(want.art) != 0;
  if (want.logo[0] && !tex_failed(want.logo) && !tex_get_larg_any(want.logo, NV_ONE_LOGO_W)) ready = 0;
  if (want.id[0] && !want.synopsis[0]) ready = 0;      // on its way: it comes with the rest
  if (!ready && t->has && now - t->restSince < TS_WAIT_MS) return;
  // One nobody saw yet is replaced, not pushed down.
  if (t->n && t->copy[0].a > 0.0f) {
    t->copy[2] = t->copy[1]; t->copy[1] = t->copy[0];
    if (t->n < 3) t->n++;
  } else if (!t->n) t->n = 1;
  t->copy[0].s = want; t->copy[0].a = t->copy[0].nameA = 0.0f; t->copy[0].waited = t->copy[0].noLogo = 0;
  t->now_ = want;
  t->has = 1;
}

static const StageAt *place;     // of the page that is drawing
static void drawPicture(const ArtLayer *l, float a, void *ctx) {
  GfxRect r = place->picture;
  GLuint t;
  (void)ctx;
  if (l->glow || !(t = tex_get_hero(l->path))) {
    if (l->r + l->g + l->b > 0.0f)
      gfx_rect((GfxRect){ r.x, r.y - r.h * 0.10f, r.w * 0.90f, r.h * 1.10f }, 0, GFX_SHADOW, 1.0f, 0, 0, 0.5f,
               l->r, l->g, l->b, 0.45f * a);
    return;
  }
  gfx_tex_aspect_current = tex_aspect(l->path);
  gfx_drift(settings_art_drift());
  gfx_rect(r, t, GFX_HERO_FULL, 0, 0, (float)place->side, 0, 0, 0, 0, a);
  gfx_drift(0);
  gfx_tex_aspect_current = 0.0f;
}

// `name`: it has no logo, and is written.
static void drawWords(const StageSays *s, float a, float nameA, int name) {
  const StageAt *p = place;
  float x = p->x, y = p->base, h = 28.0f, cx = x;
  char t[300];
  size_t k = 0;
  TxtLine l;
  GLuint tex;
  if (!s->id[0]) return;
  tex = s->logo[0] ? tex_get_larg_any(s->logo, NV_ONE_LOGO_W) : 0;
  if (tex) {
    float ap = tex_aspect(s->logo), lw, lh;
    if (ap <= 0.0f) ap = 4.0f;
    lh = p->logoH; lw = lh * ap;
    if (lw > p->logoW) { lw = p->logoW; lh = lw / ap; }
    gfx_tex_aspect_current = 0.0f;
    gfx_rect((GfxRect){ x, y - lh, lw, lh }, tex, tex_brand_dark(s->logo) ? GFX_BRAND : GFX_TEXT,
             0, 0, 0, 0.0f, 1, 1, 1, a * nameA);
  } else if (name) {
    h = txt_block(TXT_COND_TITLE2, s->name, 255, 255, 255, -1, 0, p->w, 64, 0.0f, 2);
    txt_block(TXT_COND_TITLE2, s->name, 255, 255, 255, x, y - h, p->w, 64, a * nameA, 2);
  }
  y += 26.0f;
  if (s->why[0]) {
    int ir, ig, ib;              // one white raster, colored when drawn (home.c)
    settings_accent_text(&ir, &ig, &ib);
    l = txt_line_cut(TXT_COND_CALLOUT, s->why, 255, 255, 255, 255, p->w);
    if (l.tex)
      gfx_rect((GfxRect){ (float)(int)(x + 0.5f), (float)(int)(y + 0.5f), (float)l.w, (float)l.h }, l.tex, GFX_BRAND,
               0, 0, 0, 0.0f, ir / 255.0f, ig / 255.0f, ib / 255.0f, a);
    y += 42.0f;
  }
  t[0] = 0;
  if (s->genre[0]) k = (size_t)snprintf(t, sizeof t, "%s", s->genre);
  if (s->meta[0] && k < sizeof t) snprintf(t + k, sizeof t - k, "%s%s", k ? "  \xc2\xb7  " : "", s->meta);
  h = 28.0f;
  if (t[0]) {
    l = txt_line_cut(TXT_COND_HERO_META, t, 205, 207, 212, 255,
                     p->w - (s->rating > 0 ? badge_imdb_width(s->rating) + 22.0f : 0.0f));
    txt_draw_alpha(l, x, y, a);
    cx += (float)l.w + 22.0f; h = (float)l.h;
  }
  if (s->rating > 0) badge_imdb(cx, y + (h - BADGE_H) * 0.5f, s->rating, 0, a);
  if (t[0] || s->rating > 0) y += 46.0f;
  if (s->synopsis[0])
    y += txt_block(TXT_COND_HERO_SIN, s->synopsis, 236, 237, 241, x, y, p->w, NV_ONE_LD_SIN, a, p->lines) + 20.0f;
  if (p->foot) p->foot(s->id, x, y, p->w, a);
}

void title_stage_draw(TitleStage *t, const StageAt *at, Uint32 now) {
  float ms = t->drawn && now - t->drawn < 200u ? (float)(now - t->drawn) : 16.0f;
  unsigned long before = txt_refused;
  ArtLayer want;
  int i, ready;
  t->drawn = now ? now : 1u;
  place = at;
  if (ms > 33.0f) ms = 33.0f;
  if (!t->n) return;
  if (t->now_.art[0]) live_color_set(t->now_.art, LIVE_COLOR_HOME);
  if (t->now_.logo[0]) live_color_set_logo(t->now_.logo, LIVE_COLOR_HOME);
  memset(&want, 0, sizeof want);
  snprintf(want.path, sizeof want.path, "%s", t->now_.art);
  want.r = t->now_.r; want.g = t->now_.g; want.b = t->now_.b;
  art_stack_draw(&t->art, &want, 1.0f, anim_policy_reduced, drawPicture, NULL);

  if (t->copy[0].a < 1.0f) txt_boost(6);
  if (t->copy[0].a <= 0.0f) drawWords(&t->copy[0].s, 0.0f, 0.0f, !t->copy[0].s.logo[0] || tex_failed(t->copy[0].s.logo));      // asked for unseen: that rasterizes it
  ready = txt_refused == before || ++t->copy[0].waited > 12;
  if (anim_policy_reduced || (app_snap_held() && ready)) { t->copy[0].a = 1.0f; t->n = 1; }
  else if (ready || t->copy[0].a > 0.0f) {
    t->copy[0].a = anim_clamp(t->copy[0].a + ms / TS_COPY_MS, 0.0f, 1.0f);
    for (i = 1; i < t->n; i++) t->copy[i].a -= ms / TS_COPY_MS;
    while (t->n > 1 && t->copy[t->n - 1].a <= 0.0f) t->n--;
  }
  for (i = t->n - 1; i >= 0; i--) {
    StageSays *s = &t->copy[i].s;
    float a = t->copy[i].a, was = t->copy[i].nameA;
    // A logo that failed is tried again now and then: the name stays meanwhile.
    if (!s->logo[0] || tex_failed(s->logo)) t->copy[i].noLogo = 1;
    // A name that comes after its words fades in by itself, once its text is drawn.
    if (t->copy[i].noLogo || tex_get_larg_any(s->logo, NV_ONE_LOGO_W))
      t->copy[i].nameA = a <= 2.0f * ms / TS_COPY_MS || anim_policy_reduced
                       ? 1.0f : anim_clamp(was + ms / TS_COPY_MS, 0.0f, 1.0f);
    before = txt_refused;
    if (a > 0.0f) drawWords(s, anim_smooth(a), anim_smooth(t->copy[i].nameA), t->copy[i].noLogo);
    if (was <= 0.0f && t->copy[i].nameA < 1.0f && txt_refused != before) t->copy[i].nameA = 0.0f;
  }
}
