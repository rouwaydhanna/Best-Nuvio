// Discover works in Search and as a screen of its own in the top navigation.
#include "discover.h"
#include "lang.h"
#include "discovery.h"
#include "catalog.h"
#include "addons.h"
#include "gfx.h"
#include "text.h"
#include "tex_cache.h"
#include "settings.h"
#include "layout.h"
#include "anim.h"
#include "recent_searches.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

static int screenFull;
#define DC_COLS (screenFull ? 6 : 4)
#define DC_MAX (CAT_MAX + VT_MAX)
#define DC_X (screenFull ? 52.0f : settings_content_x() + 495.0f)
#define DC_RIGHT (screenFull ? NV_SCREEN_W - 52.0f : NV_SCREEN_W - NV_CONTENT_PAD)
#define DC_GAP_X 14.0f
#define DC_W ((DC_RIGHT - DC_X - (DC_COLS - 1) * DC_GAP_X) / DC_COLS)
#define DC_H (DC_W * 1.5f)
#define DC_GAP_Y (screenFull ? 78.0f : 18.0f)
#define DC_Y (screenFull ? 340.0f : 334.0f)
#define DC_FILTER_Y (screenFull ? 230.0f : 268.0f)
#define DC_FILTER_H (screenFull ? 76.0f : 48.0f)
#define DC_FILTER_GAP 10.0f
#define DC_FILTER_W ((DC_RIGHT - DC_X - 2.0f * DC_FILTER_GAP) / 3.0f)

static const struct { const char *id, *name_str; } genres[] = {
  {"", "All genres"}, {"Action", "Action"}, {"Adventure", "Adventure"},
  {"Animation", "Animation"}, {"Comedy", "Comedy"}, {"Crime", "Crime"},
  {"Documentary", "Documentary"}, {"Drama", "Drama"},
  {"Family", "Family"}, {"Fantasy", "Fantasy"}, {"Horror", "Horror"},
  {"Mystery", "Mystery"}, {"Romance", "Romance"}, {"Sci-Fi", "Science Fiction"},
  {"Thriller", "Thriller"}
};
#define DC_GEN_N ((int)(sizeof genres / sizeof genres[0]))

static int kind, catalog, genre_name, field, list, cursor, focus, quit, request;
static int visible_ones[DC_MAX], nVisible, lastN = -1;
// Indexes opened by IMDb: different catalogs repeat the same title.
// The catalog revision may change during loading, so rebuilding
// the grid has to cost O(n), including on the TV.
static int watched2[4096];
static unsigned lastRevision;
static float scrollY, velY;
static float chevronIsOpen[3], chevronVel[3];
static DescCatalog chosen;
static int hasChosen;
// "Todos" starts with the Home and continues, page by page, through the
// catalogs. We keep the pages outside cat_* so as not to alter the Home's rows.
static CatItem *moreItems;
static int moreN, moreCap, allCat, allRead, allIsOpen;

static void clearAll(void) {
  free(moreItems); moreItems = NULL; moreN = moreCap = 0;
  allCat = allRead = allIsOpen = 0;
}

static const char *kindId(void) { return kind ? "series" : "movie"; }
static int catalogN(void) { return desc_discover_n(kindId()); }

static int contains(const char *text, const char *search) {
  if (!text || !search || !*search) return 0;
  size_t n = strlen(search);
  for (; *text; text++) if (!strncasecmp(text, search, n)) return 1;
  return 0;
}
static int passesGenre(const CatItem *it) {
  if (!genre_name) return 1;
  return contains(it->genre_name, genres[genre_name].id) ||
         contains(it->genre_name, genres[genre_name].name_str);
}
static int itemRaw(int i, CatItem *out) {
  if (catalog) return desc_see_all_item(i, out);
  if (i >= cat_n()) {
    i -= cat_n();
    if (i < 0 || i >= moreN) return 0;
    *out = moreItems[i];
    return 1;
  }
  const CatItem *p = cat_item(i);
  if (!p) return 0;
  *out = *p;
  return 1;
}
static void rebuild(void) {
  int n = catalog ? desc_see_all_n() : cat_n() + moreN;
  unsigned rev = catalog ? 0 : cat_revision();
  if (n == lastN && rev == lastRevision) return;
  lastN = n; lastRevision = rev; nVisible = 0;
  memset(watched2, 0, sizeof watched2);
  for (int i = 0; i < n && nVisible < DC_MAX; i++) {
    CatItem it;
    if (!itemRaw(i, &it) || strcmp(it.kind, kindId()) ||
        !it.title_text[0] || !passesGenre(&it)) continue;
    // The same movie may arrive in several Home rows.
    if (!catalog && it.imdb[0]) {
      unsigned hash = 2166136261u;
      for (const unsigned char *p = (const unsigned char *)it.imdb; *p; p++)
        hash = (hash ^ *p) * 16777619u;
      unsigned pos = hash & 4095u;
      while (watched2[pos]) {
        CatItem other;
        if (itemRaw(watched2[pos] - 1, &other) && !strcmp(other.imdb, it.imdb)) break;
        pos = (pos + 1u) & 4095u;
      }
      if (watched2[pos]) continue;
      watched2[pos] = i + 1;
    }
    visible_ones[nVisible++] = i;
  }
  if (focus >= nVisible) focus = nVisible ? nVisible - 1 : 0;
}
static void openCatalog(void) {
  clearAll();
  lastN = -1; focus = 0; scrollY = velY = 0;
  hasChosen = catalog > 0 &&
    desc_discover_item(kindId(), catalog - 1, &chosen);
  if (!hasChosen) { catalog = 0; return; }
  const char *base = addons_base(chosen.addon);
  if (!base || !base[0]) { catalog = 0; hasChosen = 0; return; }
  desc_see_all_filter(base, kindId(), chosen.id,
                      genre_name && chosen.acceptsGenre ? genres[genre_name].id : "");
}

void discover_start(void) {
  screenFull = 0;
  clearAll();
  kind = catalog = genre_name = field = list = cursor = focus = quit = 0;
  request = -1; hasChosen = 0; lastN = -1; lastRevision = 0;
  scrollY = velY = 0;
  memset(chevronIsOpen, 0, sizeof chevronIsOpen);
  memset(chevronVel, 0, sizeof chevronVel);
}
void discover_start_screen(void) {
  discover_start();
  screenFull = 1;
}
void discover_shortcut(int idx_) {
  static const int kinds[] = {0,1,0,0,0,0};
  static const int genresShortcut[] = {0,0,4,1,10,6};
  if (idx_ < 0 || idx_ >= 6) return;
  kind = kinds[idx_];
  catalog = 0;
  genre_name = genresShortcut[idx_];
  field = -1;
  focus = 0;
  list = 0;
  openCatalog();
  rebuild();
}
void discover_hide(void) { list = 0; quit = 0; }
int discover_wants_quit(void) { int v = quit; quit = 0; return v; }
int discover_asked_open(int *idx_) {
  if (request < 0) return 0;
  if (idx_) *idx_ = request;
  request = -1;
  return 1;
}
static int options(void) {
  return list == 1 ? 2 : list == 2 ? 1 + catalogN() : DC_GEN_N;
}
void discover_event(const SDL_Event *e) {
  if (e->type != SDL_KEYDOWN) return;
  SDL_Keycode k = e->key.keysym.sym;
  if (k == SDLK_ESCAPE || k == SDLK_AC_BACK || k == SDLK_BACKSPACE ||
      e->key.keysym.scancode == NV_SCANCODE_BACK) {
    if (list) list = 0; else quit = 1;
    return;
  }
  if (list) {
    if (k == SDLK_DOWN && cursor + 1 < options()) cursor++;
    else if (k == SDLK_UP && cursor > 0) cursor--;
    else if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
      if (list == 1) { kind = cursor; catalog = genre_name = 0; openCatalog(); }
      else if (list == 2) { catalog = cursor; openCatalog(); }
      else { genre_name = cursor; openCatalog(); }
      list = 0;
    }
    return;
  }
  if (field >= 0) {
    if (k == SDLK_LEFT && field > 0) field--;
    else if (k == SDLK_LEFT && !screenFull) quit = 1;
    else if (k == SDLK_RIGHT && field < 2) field++;
    else if (k == SDLK_DOWN && nVisible) { field = -1; focus = 0; }
    else if (k == SDLK_UP) quit = 1; // returns focus to the Search keyboard
    else if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
      list = field + 1;
      cursor = field == 0 ? kind : field == 1 ? catalog : genre_name;
    }
    return;
  }
  if (k == SDLK_LEFT && focus > 0) focus--;
  else if (k == SDLK_LEFT && !screenFull) quit = 1;
  else if (k == SDLK_RIGHT && focus + 1 < nVisible) focus++;
  else if (k == SDLK_DOWN && focus + DC_COLS < nVisible) focus += DC_COLS;
  else if (k == SDLK_UP) {
    if (focus < DC_COLS) field = focus == 0 ? 0 : focus == 1 ? 1 : 2;
    else focus -= DC_COLS;
  } else if ((k == SDLK_RETURN || k == SDLK_KP_ENTER) && focus < nVisible) {
    CatItem it;
    if (itemRaw(visible_ones[focus], &it)) {
      int idx = catalog || visible_ones[focus] >= cat_n()
              ? cat_index_by_imdb(it.imdb) : visible_ones[focus];
      if (idx < 0) idx = cat_append(&it);
      if (idx >= 0) request = idx;
    }
  }
  if (catalog && focus >= nVisible - DC_COLS * 2 && !desc_see_all_end())
    desc_see_all_more();
}

static void loadAll(void) {
  if (moreN >= VT_MAX || allCat >= catalogN()) return;
  if (!allIsOpen) {
    DescCatalog c;
    if (!desc_discover_item(kindId(), allCat, &c)) return;
    const char *base = addons_base(c.addon);
    if (!base || !*base) { allCat++; return; }
    desc_see_all_filter(base, kindId(), c.id,
                        genre_name && c.acceptsGenre ? genres[genre_name].id : "");
    allRead = 0;
    allIsOpen = 1;
    return;
  }
  int n = desc_see_all_n();
  while (allRead < n && moreN < VT_MAX) {
    if (moreN == moreCap) {
      int cap = moreCap ? moreCap * 2 : 64;
      if (cap > VT_MAX) cap = VT_MAX;
      CatItem *p = realloc(moreItems, sizeof *p * (size_t)cap);
      if (!p) return;
      moreItems = p; moreCap = cap;
    }
    if (desc_see_all_item(allRead, &moreItems[moreN])) moreN++;
    allRead++;
  }
  if (!desc_see_all_loading()) {
    if (desc_see_all_end() || desc_see_all_error()) {
      allCat++; allIsOpen = 0;
    } else desc_see_all_more();
  }
}
void discover_update(float dt, Uint32 now) {
  (void)now;
  for (int i = 0; i < 3; i++)
    chevronIsOpen[i] = anim_spring2(&chevronVel[i], chevronIsOpen[i],
                                  list == i + 1 ? 1.0f : 0.0f, dt, 24.0f);
  if (catalog) {
    DescCatalog current;
    if (!hasChosen || !desc_discover_item(kindId(), catalog - 1, &current) ||
        current.addon != chosen.addon || strcmp(current.id, chosen.id) ||
        !addons_base(chosen.addon)[0]) openCatalog();
  }
  else if (focus >= nVisible - DC_COLS * 2) loadAll();
  rebuild();
  float target = field >= 0 ? 0 : (float)(focus / DC_COLS) * (DC_H + DC_GAP_Y) - 65.0f;
  float maxY = DC_Y + (float)((nVisible + DC_COLS - 1) / DC_COLS) *
               (DC_H + DC_GAP_Y) - NV_SCREEN_H + 50.0f;
  if (maxY < 0) maxY = 0;
  if (target < 0) target = 0;
  if (target > maxY) target = maxY;
  scrollY = anim_spring2(&velY, scrollY, target, dt, NV_SPRING2_SCROLL);
}
static void line(TxtStyle style, const char *s, float x, float y,
                  float max, int color) {
  TxtLine t = txt_line_cut(style, s, color, color, color, 255, max);
  txt_draw(t, x, y);
}
static void dashChevron(float ax, float ay, float bx, float by,
                         float r, float g, float b) {
  const float margin = 2.0f;
  GfxRect q = {fminf(ax,bx)-margin, fminf(ay,by)-margin,
               fabsf(bx-ax)+2.0f*margin, fabsf(by-ay)+2.0f*margin};
  gfx_rect(q, 0, GFX_LINE, 1.8f/q.h,
           (bx-ax)*(by-ay) < 0.0f ? 1.0f : 0.0f, 0, margin/q.h,
           r,g,b,1);
}
static void drawChevron(float cx, float cy, float is_open,
                           float ar, float ag, float ab) {
  // The three vertices rotate around the geometric center of the filter. A text
  // glyph changes box and alignment depending on the font the TV uses.
  const float px[3] = {-9.0f, 0.0f, 9.0f};
  const float py[3] = {-5.0f, 5.0f, -5.0f};
  float x[3], y[3], ang = 3.14159265f * is_open;
  float c = cosf(ang), s = sinf(ang);
  float r = .68f + (ar-.68f)*is_open;
  float g = .68f + (ag-.68f)*is_open;
  float b = .68f + (ab-.68f)*is_open;
  for (int i = 0; i < 3; i++) {
    x[i] = cx + px[i]*c - py[i]*s;
    y[i] = cy + px[i]*s + py[i]*c;
  }
  dashChevron(x[0],y[0],x[1],y[1],r,g,b);
  dashChevron(x[1],y[1],x[2],y[2],r,g,b);
}
void discover_draw(Uint32 now, int active) {
  (void)now;
  if (screenFull) gfx_color((GfxRect){0,0,NV_SCREEN_W,NV_SCREEN_H},0,.028f,.028f,.025f,1);
  line(TXT_COND_TITLE3,
        screenFull ? "Explore" : "Recommendations for you", DC_X,
        screenFull ? 138.0f : 188.0f,
        DC_RIGHT - DC_X, 248);
  if (screenFull) line(TXT_COND_CAPTION2, "A selection from your catalog", DC_X, 188,
                       DC_RIGHT - DC_X, 178);
  const char *rot[3] = {"Type", "Catalog", "Genre"};
  const char *val[3] = {kind ? "TV Shows" : "Movies", "All", genres[genre_name].name_str};
  if (hasChosen) val[1] = chosen.name_str;
  for (int i = 0; i < 3; i++) {
    float x = DC_X + i * (DC_FILTER_W + DC_FILTER_GAP);
    GfxRect r = {x, DC_FILTER_Y, DC_FILTER_W, DC_FILTER_H};
    float ar,ag,ab; settings_accent(&ar,&ag,&ab);
    gfx_color(r, .4f, .13f, .13f, .14f, 1);
    if (active && field == i)
      gfx_ring((GfxRect){x-3,DC_FILTER_Y-3,DC_FILTER_W+6,DC_FILTER_H+6},.4f,3,ar,ag,ab,1);
    char label[200];
    snprintf(label,sizeof label,"%s: %s",i18n(rot[i]),i18n(val[i]));
    if (screenFull) {
      line(TXT_COND_CAPTION, i18n(rot[i]), x+20, DC_FILTER_Y+10, DC_FILTER_W-50, 165);
      line(TXT_COND_BODY, i18n(val[i]), x+20, DC_FILTER_Y+34, DC_FILTER_W-55, 235);
    } else line(TXT_COND_CAPTION2,label,x+16,DC_FILTER_Y+10,DC_FILTER_W-45,226);
    drawChevron(x + DC_FILTER_W - (screenFull ? 42.0f : 24.0f),
                   DC_FILTER_Y + DC_FILTER_H * .5f,
                   chevronIsOpen[i], ar, ag, ab);
  }
  gfx_crop(DC_X-8, DC_Y-8, DC_RIGHT-DC_X+16, NV_SCREEN_H-DC_Y+8);
  for (int i = 0; i < nVisible; i++) {
    float x = DC_X + (i % DC_COLS) * (DC_W + DC_GAP_X);
    float y = DC_Y + (i / DC_COLS) * (DC_H + DC_GAP_Y) - scrollY;
    if (y > NV_SCREEN_H || y + DC_H + 70 < DC_Y) continue;
    CatItem it;
    if (!itemRaw(visible_ones[i], &it)) continue;
    float ar,ag,ab; settings_accent(&ar,&ag,&ab);
    if (active && field < 0 && i == focus)
      gfx_color((GfxRect){x-4,y-4,DC_W+8,DC_H+8},.05f,ar,ag,ab,1);
    GfxRect r = {x,y,DC_W,DC_H};
    const char *art_img = it.poster[0] ? it.poster : it.backdrop;
    GLuint t = art_img[0] ? tex_get_larg(art_img, DC_W) : 0;
    if (t) {
      gfx_tex_aspect_current = tex_aspect(art_img);
      gfx_rect(r,t,GFX_CARD,0,0,0,.05f,0,0,0,1);
      gfx_tex_aspect_current = 0;
    } else gfx_color(r,.05f,NV_COLOR_SKELETON_R,NV_COLOR_SKELETON_G,NV_COLOR_SKELETON_B,1);
    if (!t) {
      line(TXT_COND_CALLOUT,it.title_text,x+14,y+DC_H-62,DC_W-28,236);
    }
    if (screenFull) {
      line(TXT_COND_CALLOUT,it.title_text,x,y+DC_H+10,DC_W,238);
      line(TXT_COND_CAPTION,it.meta,x,y+DC_H+42,DC_W,165);
    }
  }
  gfx_no_crop();
  if (!nVisible) {
    const char *state = (catalog || allIsOpen) && desc_see_all_loading() ? "Loading titles…" :
      catalog && desc_see_all_error() ? "Could not load the catalog." :
      desc_discover_n(kindId()) == 0 ? "Waiting for the addons' catalogs…" :
      "No titles match these filters.";
    line(TXT_COND_CALLOUT,state,DC_X,DC_Y+30,DC_RIGHT-DC_X,188);
  }
  // The menu sits on top of the grid, anchored to the active filter.
  if (list) {
    int total = options(), start = cursor > 4 ? cursor - 4 : 0;
    if (start + 6 > total) start = total > 6 ? total - 6 : 0;
    float x = DC_X + (list - 1) * (DC_FILTER_W + DC_FILTER_GAP);
    float y = DC_FILTER_Y + DC_FILTER_H + 8.0f;
    int shown = total - start; if (shown > 6) shown = 6;
    gfx_color((GfxRect){x,y,DC_FILTER_W,shown*56.0f+14},.06f,.12f,.115f,.11f,1);
    for (int j = 0; j < shown; j++) {
      int ix = start+j;
      char name_str[200];
      if (list == 1) snprintf(name_str,sizeof name_str,"%s",ix ? "TV Shows":"Movies");
      else if (list == 3) snprintf(name_str,sizeof name_str,"%s",genres[ix].name_str);
      else if (!ix) snprintf(name_str,sizeof name_str,"All");
      else { DescCatalog c; name_str[0]=0;
        if (desc_discover_item(kindId(),ix-1,&c))
          snprintf(name_str,sizeof name_str,"%s · %s",c.name_str,c.nameAddon);
      }
      if (ix == cursor) {
        float ar,ag,ab; settings_accent(&ar,&ag,&ab);
        gfx_color((GfxRect){x+7,y+7+j*56.0f,DC_FILTER_W-14,50},.18f,ar,ag,ab,.55f);
      }
      line(TXT_COND_CALLOUT,name_str,x+18,y+17+j*56.0f,DC_FILTER_W-36,240);
    }
  }
}
