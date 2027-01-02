#include "available.h"
#include "card_label.h"
#include "see_all.h"
#include "eyes.h"
#include "app.h"
#include "detail.h"
#include "missing_art.h"
#include "settings.h"
#include "lang.h"
#include "badges.h"
#include "discovery.h"
#include "catalog.h"
#include "gfx.h"
#include "text.h"
#include "tex_cache.h"
#include "layout.h"
#include "anim.h"
#include "settings.h"
#include "director.h"
#include "addons.h"
#include "ctxmenu.h"
#include "card_open.h"
#include "okkey.h"
#include "cloud.h"
#include "series_alias.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>

// MEASUREMENTS from the web (catalogSeeAllScreen, .seeall-card): poster 248 wide
// and radius 12. At 1920, 5 columns fit with the screen gutter on both sides.
#define VT_COLS      (timeline ? 1 : 5)
#define VT_CARD_W  248.0f
#define VT_CARD_H  (timeline ? 236.0f : VT_CARD_W * 1.5f)
#define VT_GAP_X    16.0f                 // .seeall-grid: gap 20px 16px
#define VT_GAP_Y    (20.0f + 40.0f)       // gap + the title line under the poster
// 2.0's top bar starts at the left edge, over where this header was: it goes under it.
#define VT_BAR     (settings_three_places() ? 68.0f : 0.0f)
#define VT_TOP    ((collection ? 332.0f : 244.0f) + VT_BAR)

// DETAIL PANEL, on the right. Measurements from the web (.seeall-detail), which anchors it
// explicitly to the real 1920x1080 screen: top 170, right 104, width 336.
//
// FIXED and not scrolling along: the CSS itself notes that `position: sticky` doesn't
// exist in the TV's Chromium 53 and that without `fixed` the panel vanished as soon as the owner
// scrolled down. Here there is no flow at all — it simply doesn't receive scrollY.
#define VT_PAN_W   336.0f
#define VT_PAN_X   (NV_SCREEN_W - 104.0f - VT_PAN_W)
#define VT_PAN_Y   VT_TOP
#define VT_PAN_ART_H 330.0f
#define VT_PAN_ART_W 220.0f

static int   is_open_f, focus, pedOpen = -1;
static GfxRect rectFocus;         // the card in focus as drawn
static Uint32 okSince;      // OK goes down on a title: released it opens, held it is the menu
static unsigned okOpened;   // the OK that opened this page (okkey.h)
static float anim, scrollY, velY;
static char  title_text[96];
static const ColFolder *collection;
static float cardFocus[VT_MAX], cardOpens[VT_MAX];   // see the update
static int source, tabFocus, tabCursor, timeline, ranked;
static float tabAnim[COL_SOURCE_MAX];
static int order[VT_MAX], orderN=-1;
static char catalogId[96];
static int expFocus = -1;
static char expId[64];
static char expTitle[160];
// See all keeps its info panel on the right: the focused poster does not
// expand here (Roro, 09/12: the panel vanished when it did).
#ifndef NV_VT_EXPANDS
#define NV_VT_EXPANDS 0
#endif
static Uint32 expSince;
static float expOpens;
// The chosen source HAS NO ADDRESS yet: its addon isn't installed
// on this TV, or the manifest probe hasn't responded yet. See openSource.
static int noSource;
static int group2(const char *name_str) {
  return collection && !strcmp(collection->group, name_str);
}
static void colorCollection(float *r,float *g,float *b) {
  col_color(collection,r,g,b);
  // Services keep their brand. Editorial families without a brand of their own use
  // color only for selection/state, keeping the surfaces neutral.
  if (group2("Genres")) {*r=.075f;*g=.34f;*b=.285f;}
  else if (group2("Themes")) {*r=.34f;*g=.13f;*b=.38f;}
  else if (group2("Film Collections") || group2("TV Collections"))
    {*r=.12f;*g=.27f;*b=.40f;}
}

// The source tabs belong to the same selection flow as the sources sheet.
// Keeps the accent recognizable, but blends it into the background so it doesn't become
// a loose blue/white strip over the artwork. The exception for near-white tones
// preserves the readability of the dark ink in the White and Graphite themes.
static void colorFocusSource(float *r, float *g, float *b) {
  float ar, ag, ab, k = 0.74f;
  settings_accent(&ar, &ag, &ab);
  if (0.2126f * ar + 0.7152f * ag + 0.0722f * ab > 0.88f) k = 0.88f;
  *r = 0.055f + (ar - 0.055f) * k;
  *g = 0.058f + (ag - 0.058f) * k;
  *b = 0.068f + (ab - 0.068f) * k;
}

static void focusTabSource(GfxRect r, float f, float a) {
  float ar, ag, ab, sr, sg, sb;
  GfxRect light;
  if (f <= 0.01f) return;
  settings_accent(&ar, &ag, &ab);
  light = (GfxRect){r.x - r.h * 0.45f, r.y - r.h * 0.45f,
                  r.w + r.h * 0.90f, r.h * 2.0f};
  gfx_rect(light, 0, GFX_SHADOW, 1.0f, 0, 0, 0.5f,
           ar, ag, ab, 0.16f * f * a);
  colorFocusSource(&sr, &sg, &sb);
  gfx_color(r, NV_RADIUS_PILL, sr, sg, sb, f * a);
  gfx_rect(r, 0, GFX_GLOW_TOP, NV_RADIUS_PILL, 0.24f, 0, 0.5f,
           1, 1, 1, 0.10f * f * a);
}
static const char *labelGroup(void) {
  if (group2("Directors")) return "FILMOGRAPHY";
  if (group2("Awards")) return "AWARDS & CANON";
  if (group2("Genres")) return "GENRE";
  if (group2("Themes")) return "THEME";
  if (group2("Streaming")) return "STREAMING";
  if (ranked) return "RANKING";
  return "COLLECTION";
}
static const char *subtitleGroup(void) {
  if (timeline) return "Filmography in chronological order";
  if (group2("Awards")) return ranked ? "Ranking in its original order" : "Awards list configured by the user";
  if (group2("Genres")) return "Titles of this genre in your catalog";
  if (group2("Themes")) return "A curation by theme and mood";
  if (group2("Streaming")) return "Catalog organized by service";
  return ranked ? "The ranking's original order" : "A selection from your catalog";
}

static int yearOf(const CatItem *it) {
  for(const char *s=it->meta;*s;s++)if((*s=='1'||*s=='2')&&strlen(s)>=4&&s[1]>='0'&&s[1]<='9'&&s[2]>='0'&&s[2]<='9'&&s[3]>='0'&&s[3]<='9')return atoi(s);
  return 9999;
}
static int viewItem(int i,CatItem *out) {return desc_see_all_item(timeline&&i<orderN?order[i]:i,out);}
// THE SOURCE ADDRESS, which may not exist yet.
//
// A folder that came from the ACCOUNT stores the addonId (the manifest's "id") and,
// often, no URL: what resolves it is the addon map, and it only knows the id
// after the probe has read that addon's manifest. A folder that came from the
// PACKAGE already carries the written base.
static const char *baseDaSource(const ColSource *s) {
  if (s->base[0]) return s->base;
  return s->addonId[0] ? addons_base_by_id(s->addonId) : "";
}

static void openSource(void) {
  const ColSource *s=&collection->sources[source];
  const char *base=baseDaSource(s);
  snprintf(catalogId,sizeof catalogId,"%s",s->catId);
  ranked=strstr(s->catId,"top100")||strstr(s->catId,"top250")||strstr(s->catId,"top10");
  focus=0;scrollY=velY=0;orderN=-1;
  expFocus=-1;expId[0]=expTitle[0]=0;expSince=0;expOpens=0;
  // NON-ADDON SOURCE (issue #44): "tmdb"/"trakt" coming from the site. It has no catalog
  // base — the content is requested directly from the service by
  // desc_see_all_source. "No source" here means service not configured
  // on this TV (no TMDB key / no Trakt client id), not a missing
  // addon.
  if (s->prov[0]) {
    noSource = !strcmp(s->prov,"tmdb") ? !desc_key_tmdb()[0]
                                      : !cloud_trakt_client()[0];
    snprintf(catalogId,sizeof catalogId,"%s",s->title);
    if (noSource) {
      printf("[see_all] source %s without a configured service: %s\n",
             s->prov, s->title);
      fflush(stdout);
      return;
    }
    desc_see_all_source(s);
    return;
  }
  // AN EMPTY BASE DOESN'T BECOME A REQUEST.
  //
  // desc_see_all_filter only refuses a NULL pointer, and `base` is an array inside
  // ColSource — never null, sometimes empty. With it empty the built URL became
  // "/catalog/movie/<id>.json", a RELATIVE path: on Tizen the XHR resolves
  // that against the widget's own origin, the response is index.html and nothing
  // decodes. The result on screen was the collection opening without a single poster and
  // with no explanation (issue #10). Now the screen SAYS what is missing.
  noSource = !base[0];
  if (noSource) {
    printf("[see_all] source without address: addonId=\"%s\" cat=%s/%s\n",
           s->addonId, s->type, s->catId);
    fflush(stdout);
    return;
  }
  desc_see_all_filter(base,s->type,s->catId,s->genre);
}

// The page behind stops being drawn as soon as this one is open, so fading in
// from zero flashed an empty background. The old page fades out over it instead.
static void arrive(void) {
  if (!is_open_f && app_snap_screen()) anim = 1.0f;
  okSince = 0; okOpened = okkey_opening();
}

void see_all_collection(const ColFolder *folder) {
  int i;
  if(!folder||!folder->nSources)return;
  arrive();
  memset(tabAnim, 0, sizeof tabAnim);
  memset(cardFocus, 0, sizeof cardFocus); memset(cardOpens, 0, sizeof cardOpens);
  collection=folder;source=tabCursor=0;tabFocus=folder->nSources>1;is_open_f=1;pedOpen=-1;
  timeline=!strcmp(folder->group,"Directors");
  // START ON THE FIRST SOURCE THAT HAS AN ADDRESS, and not stubbornly on source 0.
  // In a folder with several tabs it's common for only some of the addons to be installed
  // here; opening on the dead tab makes the whole folder look empty.
  for (i = 0; i < folder->nSources; i++)
    if (folder->sources[i].prov[0] || baseDaSource(&folder->sources[i])[0])
      { source = tabCursor = i; break; }
  snprintf(title_text,sizeof title_text,"%s",folder->title);openSource();
}

void see_all_open(const char *base, const char *kind, const char *catId,
                   const char *ttl) {
  arrive();
  is_open_f = 1; focus = 0; scrollY = 0.0f; velY = 0.0f; pedOpen = -1;
  expFocus=-1;expId[0]=expTitle[0]=0;expSince=0;expOpens=0;
  memset(tabAnim, 0, sizeof tabAnim);
  memset(cardFocus, 0, sizeof cardFocus); memset(cardOpens, 0, sizeof cardOpens);
  snprintf(title_text, sizeof title_text, "%s", ttl ? ttl : "");
  collection=col_by_catalog(base,kind,catId);timeline=collection&&!strcmp(collection->group,"Directors");
  source=tabCursor=tabFocus=0;orderN=-1;
  if(collection) {
    for(int i=0;i<collection->nSources;i++)if(!strcmp(collection->sources[i].catId,catId)&&!strcmp(collection->sources[i].type,kind)){source=tabCursor=i;break;}
    snprintf(title_text,sizeof title_text,"%s",collection->title);
  }
  snprintf(catalogId,sizeof catalogId,"%s",catId);
  ranked=strstr(catId,"top100")||strstr(catId,"top250")||strstr(catId,"top10");
  desc_see_all_open(base, kind, catId);
}

int see_all_is_open(void) { return is_open_f; }
int see_all_asked_open(void) { int v = pedOpen; pedOpen = -1; return v; }

static int nItems(void) { return desc_see_all_n(); }

// The grid item is NOT in the global catalog: it came from a page that only this
// screen read. It enters via cat_append so that the title screen can open it by
// index, which is how the whole app works.
static void openFocused(int menu) {
  CatItem it;
  int idx;
  if (!viewItem(focus, &it)) return;
  // Different collection sources may deliver the same arc by IMDb or
  // TMDB. Apply the map before choosing between opening and resolving the ID.
  series_alias_apply(&it);
  // TMDB source item (issue #44): the id is "tmdb:<n>", not imdb. What
  // resolves it is the on-demand path already used by the cast filmography:
  // external_ids -> imdb -> Cinemeta meta -> cat_append, and the
  // main loop's desc_title_ready opens the detail.
  // The anthology already came with card, artwork and the main series' ID. Resolving
  // the arc's tmdb: again discards that identity and may open nothing.
  if (!strncmp(it.imdb, "tmdb:", 5) && !it.imdbSource[0]) {
    desc_request_title_tmdb(atol(it.imdb + 5), !strcmp(it.kind, "series") ? "tv" : "movie");
    return;
  }
  idx = it.imdb[0] ? cat_index_by_imdb(it.imdb) : -1;
  if (idx < 0) idx = cat_append(&it);
  if (idx < 0) return;
  if (menu) {
    const CatItem *ci = cat_item(idx);
    if (!timeline && ci) card_open_from(rectFocus, rectFocus.w > rectFocus.h && ci->backdrop[0] ? ci->backdrop : ci->poster, settings_radius_poster_px());
    ctx_open(idx);
  }
  else pedOpen = idx;   // keeps the list and the position when going back
}

void see_all_event(const SDL_Event *e) {
  int n = nItems(), k, ok;
  if (!is_open_f || (e->type != SDL_KEYDOWN && e->type != SDL_KEYUP)) return;
  k = e->key.keysym.sym;
  ok = k == SDLK_RETURN || k == SDLK_KP_ENTER;
  if (e->type == SDL_KEYUP) {
    if (ok && okSince) { okSince = 0; openFocused(0); }
    return;
  }
  if (ok && okkey_is(okOpened)) return;
  if (!ok) okSince = 0;
  if (k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE ||
      e->key.keysym.scancode == NV_SCANCODE_BACK) {
    // Opened from a title page (a studio): Back is that page again.
    if (detail_return_from_see_all() || app_snap_screen()) anim = 0.0f;
    is_open_f = 0;
    return;
  }
  if(collection&&tabFocus) {
    if(k==SDLK_LEFT&&tabCursor>0)tabCursor--;
    if(k==SDLK_RIGHT&&tabCursor+1<collection->nSources)tabCursor++;
    if(k==SDLK_RETURN||k==SDLK_KP_ENTER){source=tabCursor;openSource();tabFocus=0;}
    if(k==SDLK_DOWN&&n>0)tabFocus=0;
    return;
  }
  if(k==SDLK_UP&&focus<VT_COLS&&collection){tabFocus=1;tabCursor=source;return;}
  if((k==SDLK_RETURN||k==SDLK_KP_ENTER)&&desc_see_all_error()){desc_see_all_more();return;}
  if (n < 1) return;
  if (k == SDLK_RIGHT && focus + 1 < n) focus++;
  else if (k == SDLK_LEFT && focus > 0) focus--;
  else if (k == SDLK_DOWN) { if (focus + VT_COLS < n) focus += VT_COLS;
                             // Only INTO a short last row; on it, Down stays put.
                             else if (focus / VT_COLS < (n - 1) / VT_COLS) focus = n - 1; }
  else if (k == SDLK_UP) { if (focus >= VT_COLS) focus -= VT_COLS; }
  else if (ok && !okSince) { okSince = SDL_GetTicks(); if (!okSince) okSince = 1; }
  // Nearing the end, requests the next page. Before the owner sees the emptiness,
  // and not when he is already looking at it.
  if (focus >= n - VT_COLS * 2) desc_see_all_more();
}

void see_all_update(float dt, Uint32 now) {
  float target, maxY;
  int n = nItems(), lines;
  anim = anim_spring(anim, is_open_f ? 1.0f : 0.0f, dt, NV_SPRING_SCREEN);
  if (!is_open_f) return;
  if (okSince && (Sint32)(now - okSince) >= NV_HOLD_MS) { okSince = 0; openFocused(1); }
  // THE PROBE MAY ARRIVE AFTER THE SCREEN. While the source has no address,
  // rechecking per frame costs a scan of a few strings (addons_n is
  // dozens, not thousands) and ONLY happens in the error state — so the collection
  // fills in by itself when the manifest responds, instead of requiring leaving and
  // entering again.
  if (noSource && collection) {
    const ColSource *s = &collection->sources[source];
    if (baseDaSource(s)[0]) openSource();
  }
  for (int i = 0; i < COL_SOURCE_MAX; i++) {
    float targetTab = collection && tabFocus && i == tabCursor ? 1.0f : 0.0f;
    tabAnim[i] = anim_spring(tabAnim[i], targetTab, dt,
                           targetTab > tabAnim[i] ? NV_SPRING_FOCUS : NV_SPRING_BLUR);
  }
  if(timeline&&n!=orderN) {
    int old=orderN>0&&focus<orderN?order[focus]:-1;int years[VT_MAX];
    for(int i=0;i<n;i++){CatItem it;order[i]=i;years[i]=desc_see_all_item(i,&it)?yearOf(&it):9999;}
    for(int i=1;i<n;i++){int v=order[i],j=i;while(j>0&&years[order[j-1]]>years[v]){order[j]=order[j-1];j--;}order[j]=v;}
    orderN=n;if(old>=0)for(int i=0;i<n;i++)if(order[i]==old){focus=i;break;}
  }
  { CatItem it;
    int ready = n > 0 && !timeline && !tabFocus &&
                 NV_VT_EXPANDS && settings_expand_poster() && viewItem(focus, &it) &&
                 it.backdrop[0];
    if (!ready) { expFocus=-1; expId[0]=expTitle[0]=0; expSince=0; expOpens=0; }
    else {
      if (expFocus != focus || strcmp(expId, it.imdb) ||
          strcmp(expTitle, it.title_text)) {
        expFocus=focus;
        snprintf(expId,sizeof expId,"%s",it.imdb);
        snprintf(expTitle,sizeof expTitle,"%s",it.title_text);
        expSince=now; expOpens=0;
      }
      // The transition starts when the backdrop is ready, without erasing the collection's
      // artwork while the network is still responding.
      if (now-expSince >= (Uint32)(settings_expand_poster_delay()*1000.0f)
          && tex_get_hero(it.backdrop))
        expOpens=settings_animations_reduced()?1.0f:
                anim_spring(expOpens,1.0f,dt,NV_SPRING_SCREEN);
    } }
  // Focus and expansion per card, so the ring fades and the card the focus left
  // closes, instead of both switching in one frame.
  for (int i = 0; i < VT_MAX; i++) {
    float t = i == focus && !tabFocus ? 1.0f : 0.0f;
    cardFocus[i] = anim_spring(cardFocus[i], t, dt, t > 0.5f ? NV_SPRING_FOCUS : NV_SPRING_BLUR);
    if (t > 0.5f && expOpens > 0.0f) cardOpens[i] = fmaxf(cardOpens[i], expOpens);
    else if (cardOpens[i] > 0.0f) {
      cardOpens[i] = settings_animations_reduced() ? 0.0f
                   : anim_spring(cardOpens[i], 0.0f, dt, NV_SPRING_FOCUS);
      if (cardOpens[i] < 0.005f) cardOpens[i] = 0.0f;
    }
  }
  lines = (n + VT_COLS - 1) / VT_COLS;
  // Aims the focused row at 30% of the usable height, as the rest of the app does.
  target = VT_TOP + (float)(focus / VT_COLS) * (VT_CARD_H + VT_GAP_Y)
       - NV_SCREEN_H * 0.30f;
  if(tabFocus)target=0;
  maxY = VT_TOP + (float)lines * (VT_CARD_H + VT_GAP_Y) - NV_SCREEN_H + 120.0f;
  if (maxY < 0.0f) maxY = 0.0f;
  if (target < 0.0f) target = 0.0f;
  if (target > maxY) target = maxY;
  scrollY = anim_spring2(&velY, scrollY, target, dt, NV_SPRING2_SCROLL);
}

// RIGHT PANEL: what the grid alone doesn't say — synopsis, genres, rating.
//
// Without it the owner sees 50 posters and no information; it was what was missing for the
// screen to stop being just a wall of images.
static void panel(float a) {
  CatItem it;
  float y = VT_PAN_Y;
  if (!viewItem(focus, &it)) return;

  // The side context uses the poster, never repeats the timeline's scene.
  // Keeps the 2:3 geometry even without artwork so as not to shift the metadata.
  { GfxRect r = { VT_PAN_X, y, VT_PAN_ART_W, VT_PAN_ART_H };
    const char *art_img = it.poster[0] ? it.poster : it.backdrop;
    float radius = 12.0f / VT_PAN_ART_W;
    GLuint t = art_img[0] ? tex_get_larg(art_img, VT_PAN_ART_W) : 0;
    gfx_color(r, radius, 1, 1, 1, 0.05f * a);
    if (t) {
      gfx_tex_aspect_current = tex_aspect(art_img);
      gfx_rect(r, t, GFX_CARD, 0, 0, 0, radius, 0, 0, 0, a);
      gfx_tex_aspect_current = 0.0f;
    } else {
      TxtLine missing = txt_line_cut(TXT_COND_HERO_META, "No poster", 185, 191, 204, 255, r.w-24);
      txt_draw_alpha(missing, r.x+(r.w-missing.w)*.5f, r.y+(r.h-missing.h)*.5f, a);
    } }
  y += VT_PAN_ART_H + 18.0f;
  float badgeW=badges_draw(badges_provider(it.provName),VT_PAN_X,y,VT_PAN_W,28,a);
  if(badgeW>0)y+=40;

  // LOGO in place of the title when it exists (max 264x82 on the web); the written name
  // in the interface font only when there is no logo.
  { GLuint tl = it.logo[0] ? tex_get_larg(it.logo, 264.0f) : 0;
    float ap = it.logo[0] ? tex_aspect(it.logo) : 0.0f;
    if (tl && ap > 0.0f) {
      float wL = 264.0f, hL = wL / ap;
      if (hL > 82.0f) { hL = 82.0f; wL = hL * ap; }
      { GfxRect rl = { VT_PAN_X, y, wL, hL };
        GfxMode m = tex_brand_dark(it.logo) ? GFX_BRAND : GFX_TEXT;
        gfx_tex_aspect_current = 0.0f;
        gfx_rect(rl, tl, m, 0, 0, 0, 0.0f, 1, 1, 1, a); }
      y += hL + 4.0f;
    } else {
      TxtLine t = txt_line_cut(TXT_COND_HEADLINE, it.title_text, 245, 245, 245, 255,
                                   VT_PAN_W);
      txt_draw_alpha(t, VT_PAN_X, y, a);
      y += t.h + 6.0f;
    } }

  if (it.genre_name[0]) {
    TxtLine t = txt_line_cut(TXT_COND_CAPTION, it.genre_name, 220, 231, 244, 255,
                                 VT_PAN_W);
    txt_draw_alpha(t, VT_PAN_X, y, a * 0.72f);
    y += t.h + 6.0f;
  }
  // Rating pill, in the IMDb yellow the web uses (245,197,24).
  if (it.rating > 0) {
    char n[16];
    snprintf(n, sizeof n, "%.1f", it.rating / 10.0f);
    { TxtLine t = txt_line(TXT_COND_CAPTION, n, 23, 19, 10, 255);
      GfxRect r = { VT_PAN_X, y + 8.0f, t.w + 26.0f, t.h + 8.0f };
      gfx_color(r, 8.0f / (t.h + 8.0f), 0.961f, 0.773f, 0.094f, 0.92f * a);
      txt_draw_alpha(t, VT_PAN_X + 13.0f, y + 12.0f, a);
      y += r.h + 14.0f; }
  }
  if (it.meta[0]) {
    TxtLine t = txt_line_cut(TXT_COND_DET_META2, it.meta, 240, 240, 240, 255,
                                 VT_PAN_W);
    txt_draw_alpha(t, VT_PAN_X, y, a * 0.92f);
    y += t.h + 12.0f;
  }
  if (it.synopsis[0]) {
    // As far as fits without passing the usable base (the web cuts at
    // max-height: 100% - 210).
    int lines = (int)((NV_SCREEN_H - 48.0f - y) / 34.0f);
    if (lines > 8) lines = 8;
    if (lines > 0)
      txt_block(TXT_COND_DET_META2, it.synopsis, 236, 236, 236,
                VT_PAN_X, y, VT_PAN_W, 34.0f, a * 0.86f, lines);
  }
}

static const char *portraitLocal(const ColFolder *folder) {
  static char path_str[700];
  if (!folder || !folder->frameDir[0]) return "";
  snprintf(path_str, sizeof path_str, "%s/portrait.png", folder->frameDir);
  if (access(path_str, R_OK) == 0) return path_str;
  snprintf(path_str, sizeof path_str, "%s/portrait.jpg", folder->frameDir);
  return access(path_str, R_OK) == 0 ? path_str : "";
}

// A single full-width artwork, dissolving into the same color as the body. Directors uses
// the local vertical portrait when the package already has it; this collection's horizontal
// hero is a neutral placeholder and only adds a layer with no information.
// Uses the existing shaders and cache, without blur or new per-frame textures.
static void themeBackground(float a) {
  if(collection) {
    if(collection->editorial) {
      GLuint art=tex_get_hero(collection->detailHero);
      /* The content starts at 332; the separate detail illustration ends at 320. */
      GfxRect header={0,0,1920,320};
      if(collection->editorial==2&&tex_aspect(collection->detailHero)>0) {
        float aspect=tex_aspect(collection->detailHero);
        header.w=fminf(1920,header.h*aspect);header.h=header.w/aspect;
        header.x=1920-header.w;
      }
      if(art)gfx_rect(header,art,collection->editorial==2?GFX_EDITORIAL:GFX_TEXT,0,0,0,0,1,1,1,a);
      return;
    }
    if(group2("Directors")) {
      const char *photo=portraitLocal(collection);
      if(!photo[0]) {
        director_request(collection->title);
        photo=director_photo(collection->title);
      }
      GLuint tp=photo[0]?tex_get_larg(photo,260.0f):0;
      if(tp) {
        // The selected item's panel starts at VT_PAN_Y. The portrait occupies
        // only the header and ends before it, without crossing poster or
        // synopsis like a second layer.
        GfxRect rp={1660,18,260,300};
        gfx_tex_aspect_current=tex_aspect(photo);
        gfx_rect(rp,tp,GFX_PORTRAIT,
                 0,0,0,0,0,0,0,a*.88f);
        gfx_tex_aspect_current=0;
      }
    } else {
      const char *art=collection->hero[0]?collection->hero:collection->cover;
      GLuint tex=art[0]?tex_get_hero(art):0;
      if(tex) {
        gfx_tex_aspect_current=tex_aspect(art);
        gfx_rect((GfxRect){0,0,NV_SCREEN_W,620},tex,GFX_HERO_FULL,
                 0,0,0,0,0,0,0,a*.38f);
        gfx_tex_aspect_current=0;
      }
    }
  }
}

static void focusBackground(float a) {
  CatItem it;
  if (expOpens <= 0.01f || !viewItem(focus,&it) || !it.backdrop[0]) return;
  GLuint tex=tex_get_hero(it.backdrop);
  if (!tex) return;
  gfx_tex_aspect_current=tex_aspect(it.backdrop);
  gfx_rect((GfxRect){0,0,NV_SCREEN_W,640},tex,GFX_HERO_FULL,
           0,0,0,0,0,0,0,a*expOpens);
  gfx_tex_aspect_current=0;
}

static void focusHeader(float a,float x0) {
  CatItem it;
  if (expOpens <= 0.01f || !viewItem(focus,&it)) return;
  a*=expOpens;
  { GLuint tl=it.logo[0]?tex_get_larg(it.logo,500):0;
    float ap=tl?tex_aspect(it.logo):0;
    if (tl && ap>0) {
      float w=500,h=w/ap;
      if(h>95){h=95;w=h*ap;}
      gfx_rect((GfxRect){x0,54+VT_BAR,w,h},tl,
               tex_brand_dark(it.logo)?GFX_BRAND:GFX_TEXT,
               0,0,0,0,1,1,1,a);
    } else {
      TxtLine t=txt_line_cut(TXT_COND_TITLE1,it.title_text,245,245,247,255,880);
      txt_draw_alpha(t,x0,52+VT_BAR,a);
    } }
  { char info[340];
    const char *kind=!strcmp(it.kind,"series")?i18n("TV Show"):i18n("Movie");
    snprintf(info,sizeof info,"%s%s%s",it.genre_name[0]?it.genre_name:kind,
             it.meta[0]?"  ·  ":"",it.meta);
    TxtLine m=txt_line_cut(TXT_COND_HERO_META,info,209,213,220,255,920);
    txt_draw_alpha(m,x0,158+VT_BAR,a); }
  if(it.synopsis[0])
    txt_block(TXT_COND_DET_META2,it.synopsis,236,238,241,x0,201+VT_BAR,900,31,a,3);
}

static void themeHeader(float a,float x0) {
  float r,g,b;colorCollection(&r,&g,&b);
  TxtLine eyebrow=txt_line(TXT_COND_HERO_META,labelGroup(),197,202,211,255);
  txt_draw_alpha(eyebrow,x0,40+VT_BAR,a);
  int ehDirector=collection&&!strcasecmp(collection->group,"Directors");
  // A director collection's wordmark may contain a head or composed
  // lettering. In the filmography header, the textual name and the clean portrait
  // keep the identity legible without duplicating the same visual information.
  GLuint logo=!ehDirector&&collection&&!collection->editorial&&collection->logo[0]
             ?tex_get_larg(collection->logo,560):0;
  float aspect=logo?tex_aspect(collection->logo):0;
  if(logo&&aspect>0) {
    // Official wordmark, large enough to read from a distance. The transparent
    // PNG is imported at up to 800px, so 560px neither interpolates
    // upward nor loses the brand's original silhouette.
    float w=560.0f,h=w/aspect;if(h>108){h=108;w=h*aspect;}
    gfx_rect((GfxRect){x0,83+VT_BAR,w,h},logo,tex_brand_dark(collection->logo)?GFX_BRAND:GFX_TEXT,0,0,0,0,.96f,.97f,.98f,a);
  } else {TxtLine title=txt_line_cut(TXT_COND_TITLE1,title_text,242,243,247,255,940);txt_draw_alpha(title,x0,80+VT_BAR,a);}
  char caption[180];int n=nItems();
  if(noSource) {
    const char *pv=collection&&source<collection->nSources?collection->sources[source].prov:"";
    snprintf(caption,sizeof caption,"%s",
      !strcmp(pv,"tmdb")?i18n("TMDB is not set up on this TV."):
      !strcmp(pv,"trakt")?i18n("Trakt is not set up on this TV."):
      i18n("This collection's addon is not installed on this TV."));
  }
  else if(desc_see_all_error())snprintf(caption,sizeof caption,"Could not load. OK to try again.");
  else if(!n)snprintf(caption,sizeof caption,"%s",desc_see_all_loading()?"Loading titles…":"No titles in this list.");
  else snprintf(caption,sizeof caption,i18n("%d titles%s  ·  %s"),n,desc_see_all_end()?"":i18n(" loaded"),i18n(subtitleGroup()));
  TxtLine sub=txt_line_cut(TXT_COND_DET_META2,caption,196,202,213,255,960);txt_draw_alpha(sub,x0,192+VT_BAR,a);
  if(collection&&collection->nSources>1) {
    // TABS IN THE APP'S STANDARD (09/19/2026, "make it look more like the rest").
    // Before: a fixed 304x58 pill with ring, underline and scale on focus —
    // three signals that the rest of the app has already abandoned (see NV_COR_FOCO in
    // layout.h and the Salvos panel's tabs). Now it is the same grammar as the
    // Salvos tabs: width by the text, 52 high, FOCUS = fill
    // in the graded highlight color, with contrasting ink and no ring; OPEN without
    // focus keeps a lower mark of the same family; the others stay
    // almost transparent. `tabAnim` crosses between rest and focus instead of
    // scaling.
    const float H=52.0f,PAD=22.0f,GAP=12.0f,W=NV_SCREEN_W-x0-90;
    float larg[COL_SOURCE_MAX],pos[COL_SOURCE_MAX],px=0;
    static char rot[COL_SOURCE_MAX][180];
    int nTabs=collection->nSources;
    for(int i=0;i<nTabs;i++) {
      const ColSource *s=&collection->sources[i];
      const char *name_str=s->title;
      // WITH NO TITLE ON THE ACCOUNT, the name comes from the manifest (#76): collections.c leaves the
      // catId in place of the title when the export didn't bring one, and "mdblist.13914"
      // is not a tab name. If the manifest hasn't passed yet, the id stays.
      if(!name_str[0]||!strcmp(name_str,s->catId)) {
        const char *m=desc_name_catalog(baseDaSource(s),s->type,s->catId);
        if(m[0]) name_str=m;
      }
      snprintf(rot[i],sizeof rot[i],"%s · %s",name_str,i18n(!strcmp(s->type,"series")?"TV Shows":"Movies"));
      // Measured with the rest color; the right color is reapplied at drawing (the
      // line cache keeps both).
      larg[i]=txt_line_cut(TXT_COND_HERO_META,rot[i],176,176,176,255,420).w+PAD*2;pos[i]=px;px+=larg[i]+GAP;
    }
    // SCROLLING BY CURSOR, not by index: the tabs have different widths,
    // so "six at a time" no longer exists. The tab with the cursor (or the open one,
    // when the cursor is on the grid) enters whole; the scroll only moves what
    // it needs to, and the rest of the strip stays where it was.
    static float rol; int target=tabFocus?tabCursor:source;
    float ini=pos[target],end_pos=pos[target]+larg[target];
    if(end_pos-rol>W)rol=end_pos-W; if(ini-rol<0)rol=ini;
    if(rol<0)rol=0;
    gfx_crop(x0-6,244+VT_BAR,W+12,H+12);
    for(int i=0;i<nTabs;i++) {
      float x=x0+pos[i]-rol;
      if(x+larg[i]<x0-6||x>x0+W+6)continue;
      int selected=source==i;
      float fa=tabAnim[i];
      GfxRect pill={x,253+VT_BAR,larg[i],H};
      if (selected) {
        float sr, sg, sb; colorFocusSource(&sr, &sg, &sb);
        gfx_color(pill, NV_RADIUS_PILL, sr, sg, sb,
                a * (0.62f + 0.38f * fa));
      } else gfx_color(pill,NV_RADIUS_PILL,1,1,1,.04f*a*(1-fa));
      if(fa>.001f) focusTabSource(pill, fa, a);
      int color=176;
      if (selected) {   // over the pill at rest, 62% of the source color
        float sr, sg, sb; colorFocusSource(&sr, &sg, &sb);
        color=settings_ink_on(sr*.62f,sg*.62f,sb*.62f)<128?60:238;
      }
      TxtLine t=txt_line_cut(TXT_COND_HERO_META,rot[i],color,color,color,255,420);
      txt_draw_ink(TXT_COND_HERO_META,rot[i],420,color,settings_ink_focus(),fa,
                   x+PAD,pill.y+(H-t.h)*.5f,a);
    }gfx_no_crop();
  }
}

static void timelineCard(int i,float cy,float a,float x0) {
  CatItem it;if(!viewItem(i,&it))return;
  int sel=i==focus&&!tabFocus;float r,g,b;colorCollection(&r,&g,&b);
  // The line organizes the chronology; it is not a decorative card border.
  gfx_color((GfxRect){x0+109,cy-30,2,VT_CARD_H+VT_GAP_Y},0,.48f,.47f,.46f,a*.6f);
  gfx_color((GfxRect){x0+102,cy+24,16,16},.5f,sel?.95f:r,sel?.95f:g,sel?.97f:b,a);
  char year[16];int y=yearOf(&it);if(y==9999)snprintf(year,sizeof year,"—");else snprintf(year,sizeof year,"%d",y);
  TxtLine yr=txt_line(TXT_COND_CW_TITLE,year,219,210,195,255);txt_draw_alpha(yr,x0,cy+14,a);
  float x=x0+158;GfxRect card={x,cy,1000,VT_CARD_H};
  if(sel)gfx_color((GfxRect){x-4,cy-4,1008,VT_CARD_H+8},.045f,.94f,.95f,.97f,a);
  gfx_color(card,.04f,.09f,.095f,.105f,a);
  const char *art=it.backdrop[0]?it.backdrop:it.poster;GLuint tex=art[0]?tex_get_larg(art,390):0;
  if(tex){gfx_tex_aspect_current=tex_aspect(art);gfx_rect((GfxRect){x+12,cy+12,376,212},tex,GFX_CARD,0,0,0,.04f,0,0,0,a);gfx_tex_aspect_current=0;}
  else { gfx_color((GfxRect){x+12,cy+12,376,212},.04f,.16f,.16f,.18f,a);
         txt_draw_alpha(txt_line(TXT_COND_MINI,"No artwork",184,188,198,255),
                            x+158,y+104,a*.9f); }
  TxtLine name=txt_line_cut(TXT_COND_CW_TITLE,it.title_text,242,243,247,255,550);txt_draw_alpha(name,x+418,cy+22,a);
  TxtLine genre=txt_line_cut(TXT_COND_HERO_META,it.genre_name,187,194,207,255,550);txt_draw_alpha(genre,x+418,cy+64,a);
  txt_block(TXT_COND_DET_META2,it.synopsis,209,214,225,x+418,cy+106,545,30,a,3);
}

void see_all_draw(Uint32 now) {
  float a = anim, x0 = settings_content_x();
  int n = nItems(), i;
  (void)now;
  if (a < 0.01f) return;
  { GfxRect screen = { 0, 0, NV_SCREEN_W, NV_SCREEN_H };
    gfx_color(screen, 0.0f, NV_COLOR_BG_R, NV_COLOR_BG_G, NV_COLOR_BG_B, a); }
  if(expOpens<0.99f) themeBackground(a*(1.0f-expOpens));
  focusBackground(a);

  // THE GRID IS CLIPPED BELOW THE HEADER.
  //
  // The header was already drawn at a fixed position, but the posters passed BEHIND
  // it when scrolling — the title sat over moving image and became
  // "background". The clipping solves it without needing an opaque strip: what goes up past the
  // top is simply not drawn.
  gfx_crop(0.0f, VT_TOP - 12.0f, NV_SCREEN_W, NV_SCREEN_H - VT_TOP + 12.0f);
  for (i = 0; i < n; i++) {
    float cx = x0 + (float)(i % VT_COLS) * (VT_CARD_W + VT_GAP_X);
    float cy = VT_TOP + (float)(i / VT_COLS) * (VT_CARD_H + VT_GAP_Y) - scrollY;
    CatItem it;
    GLuint t;
    // SAME radius as the home posters: `posterCardCornerRadiusDp` (12dp x 2 =
    // 24px), a fraction of the SMALLER side because the shader's SDF is normalized. The
    // fixed NV_RADIUS_CARD that was here gave a different corner from the rest of the
    // app, and the grid read as another screen.
    float radius = settings_radius_poster_px() / VT_CARD_W;
    float wide=fmaxf(VT_CARD_H*16.0f/9.0f-VT_CARD_W,0.0f);
    float opens=i<VT_MAX?cardOpens[i]:0.0f, fCard=i<VT_MAX?cardFocus[i]:0.0f;
    for (int k=i-i%VT_COLS;k<i&&k<VT_MAX;k++) cx+=wide*cardOpens[k];
    float cardW=VT_CARD_W+wide*opens;
    if (i / VT_COLS == focus / VT_COLS && !tabFocus) cx += card_open_shift(i - focus);
    if (i == focus) rectFocus = (GfxRect){ cx, cy, cardW, VT_CARD_H };
    if (cy > NV_SCREEN_H || cy + VT_CARD_H + 40.0f < VT_TOP - 12.0f) continue;
    if(timeline){timelineCard(i,cy,a,x0);continue;}
    if (!viewItem(i, &it)) continue;
    { GfxRect r = { cx, cy, cardW, VT_CARD_H };
      if (fCard > 0.01f && !eyes_card(r, radius, fCard, a)) {
        GfxRect ring = { cx - 4, cy - 4, cardW + 8, VT_CARD_H + 8 };
        gfx_color(ring, settings_radius_poster_px() / (cardW + 8.0f), 1, 1, 1, a * fCard);
      }
      const char *art=opens>0.5f&&it.backdrop[0]?it.backdrop:
                      it.poster[0]?it.poster:it.backdrop;
      if (opens>0.01f && opens<=0.5f && it.backdrop[0])
        (void)tex_get_larg(it.backdrop,VT_CARD_H*16.0f/9.0f);
      t = art[0] ? tex_get_larg(art,cardW) : 0;
      if (!t && opens>0.5f && it.poster[0]) {
        art=it.poster;
        t=tex_get_larg(art,VT_CARD_W);
      }
      if (t) {
        gfx_tex_aspect_current = tex_aspect(art);
        gfx_rect(r, t, GFX_CARD, fCard, 0, 0, radius, 0, 0, 0, a);
        gfx_tex_aspect_current = 0.0f;
      } else {
        // Skeleton while the artwork doesn't arrive — the same color as the rest of the app.
        if (art[0] && !tex_failed(art))
          gfx_skeleton(r, radius, NV_COLOR_SKELETON_R, NV_COLOR_SKELETON_G,
                        NV_COLOR_SKELETON_B, a);
        else if (settings_style16())
          art_missing_draw(r, radius, it.title_text, 0, a);
        else
          gfx_color(r, radius, NV_COLOR_SKELETON_R, NV_COLOR_SKELETON_G,
                  NV_COLOR_SKELETON_B, a);
      } }
    // AVAILABILITY BADGES, as on the Home cards (Roro, 09/12: See all lacked
    // the source labels). Same cache, so cards seen on Home show at once.
    card_labels(&it, cx, cy, cardW, VT_CARD_H, fCard, a);
    if (opens>0.5f) {
      GfxRect card={cx,cy,cardW,VT_CARD_H};
      gfx_rect(card,0,GFX_VEIL,0,0,0,radius,0,0,0,a*opens*.76f);
      { GLuint logo=it.logo[0]?tex_get_larg(it.logo,cardW*.40f):0;
        float ap=logo?tex_aspect(it.logo):0;
        if(logo&&ap>0) {
          float w=cardW*.40f,h=w/ap;
          if(h>78){h=78;w=h*ap;}
          gfx_rect((GfxRect){cx+20,cy+VT_CARD_H-h-20,w,h},logo,
                   tex_brand_dark(it.logo)?GFX_BRAND:GFX_TEXT,
                   0,0,0,0,1,1,1,a*opens);
        } else {
          TxtLine name=txt_line_cut(TXT_COND_CALLOUT,it.title_text,250,250,252,255,cardW-40);
          txt_draw_alpha(name,cx+20,cy+VT_CARD_H-name.h-20,a*opens);
        } }
    }
    txt_draw_ink(TXT_COND_DET_META2, it.title_text, VT_CARD_W, 214, 255, fCard,
                 cx, cy + VT_CARD_H + 10.0f,
                 a * (0.86f + 0.14f * fCard) * (1.0f - opens));
    if(ranked) {
      char rank[8];snprintf(rank,sizeof rank,"%d",i+1);
      TxtLine edge=txt_line(TXT_RANK,rank,234,236,241,255),ink=txt_line(TXT_RANK,rank,17,18,22,255);
      float x=cx-10,y=cy+VT_CARD_H-edge.h;
      for(int dx=-2;dx<=2;dx+=2)for(int dy=-2;dy<=2;dy+=2)txt_draw_alpha(edge,x+dx,y+dy,a);
      txt_draw_alpha(ink,x,y,a);
    }
  }
  // Badge preload: the cards around the focus, nearest first (available.h).
  if (n > 0 && !timeline && avail_wants_candidates(SDL_GetTicks(), 500000 + focus)) {
    int of = focus - 2 * VT_COLS, until = focus + 3 * VT_COLS;
    if (of < 0) of = 0;
    if (until > n) until = n;
    for (int k = of; k < until; k++) {
      CatItem ci;
      if (viewItem(k, &ci)) avail_candidate(&ci, k > focus ? k - focus : focus - k);
    }
    avail_step();
  }
  if(!n&&desc_see_all_loading())for(int i=0;i<5;i++)
    gfx_color((GfxRect){x0+i*264,VT_TOP,248,372},.06f,.12f,.13f,.15f,a);
  gfx_no_crop();

  // HEADER over the clipping, so it never competes with the artwork.
  themeHeader(a*(1.0f-expOpens),x0);
  focusHeader(a,x0);

  // The row that makes room for an open card reaches into the panel's place.
  if (n > 0 && expOpens < 0.99f && card_open_k() < 0.99f) panel(a*(1.0f-expOpens)*(1.0f-card_open_k()));
}
