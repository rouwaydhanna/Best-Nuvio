// Top navigation: profile on the left, destinations in the middle, bell,
// Settings and clock on the right.
//
// ICON CAPSULE (Roro, 2026-12-07: "should they have icons instead, and expand
// to icon + text when you navigate to one?"). Each tab is a Lucide outline
// icon in a fixed-width cell. ONE cell at a time opens to icon + label: the
// focused tab while the D-pad is in the bar, otherwise the tab whose screen is
// up, so you always see where you are. Cell widths are springs, so the capsule
// breathes as focus moves and the label slides out of the icon (clipped to
// its cell) instead of popping in.
#include "menu.h"
#include "eyes.h"
#include "profiles.h"
#include "tex_cache.h"
#include "gfx.h"
#include "text.h"
#include "anim.h"
#include "layout.h"
#include "settings.h"
#include "live_tv.h"
#include "buttons.h"
#include "pointer.h"
#include "notices.h"
#include <stdio.h>
#include <string.h>
#include <time.h>

#define NAV_Y             28.0f
#define NAV_H             72.0f
#define NAV_CELL_CLOSED 76.0f
#define NAV_LABEL_GAP     12.0f
#define NAV_LABEL_SLACK   22.0f
#define NAV_MARGIN          8.0f
#define NAV_ICON         34.0f
#define NAV_AVATAR        50.0f
#define NAV_PROFILE_X      76.0f
#define NAV_SETTINGS_X   1734.0f
// Notifications bell, left of Settings (1.6.18 has the same pair).
#define NAV_NOTICES_X    1644.0f
#define NAV_HOUR_RIGHT 1882.0f
#define NAV3_CLOCK_RIGHT 1656.0f   // 2.0: the clock comes first, Settings stays far right
#define NAV_POP_X         40.0f
#define NAV_POP_Y        112.0f
#define NAV_POP_W        372.0f
#define NAV_POP_LINE_H   70.0f
#define NAV_OPEN_MS     280.0f
#define NAV_CLOSE_MS    220.0f

// Legacy IDs stay in the enum. Settings stays out of the central group.
static const MenuDest VISIBLE[] = {
  MENU_START, MENU_FETCH, MENU_DISCOVER, MENU_LIVE, MENU_LIBRARY, MENU_SCHEDULE
};
static const char *LABELS[] = {
  "Home", "Search", "Discover", "Live TV", "Library", "Schedule"
};
static const char *ICONS[] = {
  "nav_house", "nav_search", "nav_compass", "menu_guide", "nav_library-big", "nav_calendar-days"
};
#define NAV_MAX_DESTS ((int)(sizeof VISIBLE / sizeof VISIBLE[0]))
enum { FOCUS_PROFILE, FOCUS_START, NAV_ITEMS = NAV_MAX_DESTS + 4 };
// 2.0, THREE PLACES INSTEAD OF FIVE (Settings > Look): Find is Search and
// Discover in one page, Yours is Library, Schedule and history. They are written
// out as words on the left, where the content starts, with no capsule around them.
static int three(void) { return settings_three_places(); }
static const MenuDest VISIBLE3[] = { MENU_START, MENU_FETCH, MENU_LIVE, MENU_LIBRARY };
static const char *LABELS3[] = { "Home", "Find", "Live TV", "Yours" };
#define NAV_WORD_PAD 22.0f
static int nDests(void) { return (three() ? 3 : settings_menu_discover() ? 5 : 4) + settings_live_tv(); }
static int corner, askedCorner;   // a film in the corner: one more button, before the bell
// Focus order, left to right: avatar, tabs, the film in the corner, bell, Settings.
static int focusCorner(void) { return corner ? nDests() + FOCUS_START : -1; }
static int focusNotices(void) { return nDests() + FOCUS_START + corner; }
static int focusSettings(void) { return focusNotices() + 1; }
static int ehTab(int l) { return l >= FOCUS_START && l < nDests() + FOCUS_START; }
static int indexReal(int i) {
  if (three()) return i + (i >= 2 && !settings_live_tv());
  if (i >= 2 && !settings_menu_discover()) i++;
  return i + (i >= 3 && !settings_live_tv());
}
static MenuDest destOf(int i) { return three() ? VISIBLE3[indexReal(i)] : VISIBLE[indexReal(i)]; }
static const char *labelOf(int i) { return three() ? LABELS3[indexReal(i)] : LABELS[indexReal(i)]; }

// NO PROFILE IN THE BAR (Settings > Look > Older layout, "Perfil na barra superior"
// off; Roro 2026-12-09: "drop the profile icon, I will not use it"). The tabs
// sit alone in the middle, bell + Settings + clock on the right, Settings at
// the far right. Profiles are still switched in Settings > Accounts > Manage
// profiles. On = the old layout with the avatar in the left corner.
static int noProfile(void) { return three() || settings_bar_right(); }
static float profileX(void)  { return NAV_PROFILE_X; }
static float noticesX(void)  { return three() ? 1708.0f : noProfile() ? 1682.0f : NAV_NOTICES_X; }
static float cornerX(void)   { return (three() ? NAV3_CLOCK_RIGHT - 104.0f : noticesX() - 34.0f) - 52.0f; }
static float settingsX(void) { return three() ? 1782.0f : noProfile() ? 1772.0f : NAV_SETTINGS_X; }
static float popX(void) { return NAV_POP_X; }
// The leftmost focus line: the avatar, or the first tab when it is hidden.
static int focusMin(void) { return noProfile() ? FOCUS_START : FOCUS_PROFILE; }

static int is_open;
static int isOpenPointer;
static int popupIsOpen, popupLine;
static int dest = MENU_START;
static int line;
static int changed;
static int askedSwapProfile, askedManage, askedNotices;
static float expansion;
static float animFocus[NAV_ITEMS];
static float highlight, highlightVel, highlightAlpha;
// focusBar: 1 while the bar owns the D-pad (rim + brighter glass). animActive:
// the underline under the tab whose screen is up.
static float focusBar, animActive[NAV_MAX_DESTS];
// abre[i]: 0 = icon only, 1 = icon + label. Spring, see the note at the top.
static float opens[NAV_MAX_DESTS], opensVel[NAV_MAX_DESTS];

static int indexVisible(int d) {
  for (int i = 0; i < nDests(); i++) if (destOf(i) == d) return i;
  return -1;
}

static float labelW(int i) {
  TxtLine t = txt_line(TXT_CALLOUT, labelOf(i), 255, 255, 255, 255);
  return t.w;
}
static float cellW(int i) {
  if (three()) return labelW(i) + 2.0f * NAV_WORD_PAD;
  float e = opens[i] < 0 ? 0 : opens[i] > 1 ? 1 : opens[i];
  return NAV_CELL_CLOSED + e * (labelW(i) + NAV_LABEL_GAP + NAV_LABEL_SLACK - 28.0f);
}
static float width(void) {
  float w = 2.0f * NAV_MARGIN;
  for (int i = 0; i < nDests(); i++) w += cellW(i);
  return w;
}
// Left edge of cell i, from the capsule's left edge x.
// Where the bar starts: centred, or with its first word on the content's edge.
static float barX(void) {
  return three() ? settings_content_x() - NAV_WORD_PAD - NAV_MARGIN + eyes_menu_room() : (NV_SCREEN_W - width()) * 0.5f;
}
static float cellX(float x, int i) {
  float cx = x + NAV_MARGIN;
  for (int j = 0; j < i; j++) cx += cellW(j);
  return cx;
}

static int focusDest(int d) {
  int i = indexVisible(d);
  return d == MENU_SETTINGS ? focusSettings() : i < 0 ? FOCUS_START : i + 1;
}

static int popupProfiles(void) { return profiles_n() > 0 ? profiles_n() : 1; }
static int popupLines(void) { return popupProfiles() + 1; }
static float popupHeight(void) { return 20.0f + NAV_POP_LINE_H * popupLines(); }

int menu_start(void) {
  is_open = isOpenPointer = popupIsOpen = changed = 0;
  askedSwapProfile = askedManage = 0;
  dest = MENU_START;
  line = FOCUS_START;
  expansion = 0;
  highlight = highlightVel = 0;
  highlightAlpha = 0;
  focusBar = 0;
  for (int i = 0; i < NAV_ITEMS; i++) animFocus[i] = 0;
  for (int i = 0; i < NAV_MAX_DESTS; i++) animActive[i] = opens[i] = opensVel[i] = 0;
  return 1;
}

void menu_open(void) {
  if (is_open) return;
  line = focusDest(dest);
  is_open = 1;
  isOpenPointer = 0;
}

void menu_close(void) {
  is_open = isOpenPointer = popupIsOpen = 0;
  line = focusDest(dest);
}

int menu_is_open(void) { return is_open; }
int menu_visible(void) { return 1; }
int menu_dest(void) { return dest; }
void menu_set_dest(int d) {
  if (d < 0 || d >= MENU_N) return;
  if (three()) d = d == MENU_DISCOVER ? MENU_FETCH : d == MENU_SCHEDULE ? MENU_LIBRARY : d;
  if (indexVisible(d) < 0 && d != MENU_SETTINGS) d = MENU_START;
  dest = d;
  if (!is_open) line = focusDest(d);
}
int menu_changed_dest(void) { int m = changed; changed = 0; return m; }
int menu_asked_swap_profile(void) {
  int p = askedSwapProfile;
  askedSwapProfile = 0;
  return p;
}
int menu_asked_notices(void) { int p = askedNotices; askedNotices = 0; return p; }
void menu_set_corner(int yes) {
  yes = yes != 0;
  if (yes == corner) return;
  // The bell and Settings change places by one: the focus stays on what it was on.
  if (line >= nDests() + FOCUS_START) {
    if (yes) line++;
    else if (line > nDests() + FOCUS_START) line--;
  }
  corner = yes;
}
int menu_on_corner(void) { return corner && is_open && line == focusCorner(); }
int menu_asked_corner(void) { int p = askedCorner; askedCorner = 0; return p; }
int menu_asked_manage_profiles(void) {
  int p = askedManage;
  askedManage = 0;
  return p;
}
const char *menu_label(int d) {
  int i = indexVisible(d);
  return d == MENU_SETTINGS ? "Settings" : i >= 0 ? labelOf(i) : "";
}

static void choose(void) {
  if (line == focusCorner()) {
    askedCorner = 1;
    menu_close();
    return;
  }
  if (line == focusNotices()) {
    // The bell is not a destination: it opens the notification panel over
    // whatever screen is up, and focus goes back to the content.
    askedNotices = 1;
    menu_close();
    return;
  }
  int new_one = line == focusSettings() ? MENU_SETTINGS : destOf(line - FOCUS_START);
  if (new_one != dest) { dest = new_one; changed = 1; }
  // The click changes the screen, but the cursor stays over the capsule.
  // Collapsing here made the destinations flee from the hand before the next
  // move.
  if (!isOpenPointer) menu_close();
}

void menu_event(const SDL_Event *e) {
  if (!is_open || e->type != SDL_KEYDOWN) return;
  SDL_Keycode k = e->key.keysym.sym;
  if (k == SDLK_LEFT || k == SDLK_RIGHT || k == SDLK_UP)
    isOpenPointer = 0;
  if (popupIsOpen) {
    if (k == SDLK_ESCAPE || k == SDLK_AC_BACK || k == SDLK_BACKSPACE ||
        k == SDLK_DELETE || k == SDLK_LEFT) { popupIsOpen = 0; return; }
    if (k == SDLK_UP && popupLine > 0) popupLine--;
    if (k == SDLK_DOWN && popupLine < popupLines() - 1) popupLine++;
    if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
      if (popupLine == popupProfiles()) askedManage = 1;
      else {
        const AccountProfile *p = profiles_item(popupLine);
        if (p && p->idx_ != profiles_active())
          askedSwapProfile = popupLine + 1; // zero is reserved for no request
      }
      menu_close();
    }
    return;
  }
  if (k == SDLK_ESCAPE || k == SDLK_AC_BACK || k == SDLK_BACKSPACE ||
      k == SDLK_DELETE || k == SDLK_DOWN) { menu_close(); return; }
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
    if (line == FOCUS_PROFILE) {
      popupIsOpen = 1;
      popupLine = profiles_index_suggested();
      if (popupLine < 0 || popupLine >= popupProfiles()) popupLine = 0;
    } else choose();
    return;
  }
  if (k == SDLK_LEFT && line > focusMin()) line--;
  if (k == SDLK_RIGHT && line < focusSettings()) line++;
}

void menu_update(float dt, Uint32 now) {
  (void)now;
  if (is_open && isOpenPointer && !popupIsOpen) {
    if (!pointer_active()) menu_close();
    else {
      float w = width();
      float x = barX();
      float mx = pointer_x(), my = pointer_y();
      int center = mx >= x - 12 && mx <= x + w + 12;
      int profile = !noProfile() && mx >= profileX() - 54 && mx <= profileX() + 54;
      int settings = mx >= (corner ? cornerX() : noticesX()) - 54 && mx <= settingsX() + 54;
      if (my < NAV_Y - 12 || my > NAV_Y + NAV_H + 12 ||
          (!center && !profile && !settings)) menu_close();
    }
  }
  if (line > focusSettings()) line = focusSettings();
  if (three() && (dest == MENU_DISCOVER || dest == MENU_SCHEDULE))
    dest = dest == MENU_DISCOVER ? MENU_FETCH : MENU_LIBRARY;
  if ((dest == MENU_DISCOVER && !settings_menu_discover()) || (dest == MENU_LIVE && !settings_live_tv())) {
    dest = MENU_START;
    if (!is_open) line = FOCUS_START;
  }
  int expand = is_open && !popupIsOpen && ehTab(line);
  expansion = anim_ramp(expansion, expand ? 1.0f : 0.0f, dt,
                        expand ? NAV_OPEN_MS : NAV_CLOSE_MS);
  for (int i = 0; i < NAV_ITEMS; i++)
    animFocus[i] = anim_spring(animFocus[i], is_open && i == line ? 1.0f : 0.0f,
                            dt, is_open && i == line ? NV_SPRING_FOCUS : 60.0f);
  // TWO SEPARATE SIGNALS (Roro, 2026-12-05: "no indicator that you've
  // selected a tab", and Settings lit Home too):
  //   - the FOCUS PILL (solid white) only exists while the bar has focus and
  //     sits on a tab; on the avatar, bell or Settings it fades out instead of
  //     falling back to the active tab;
  //   - the ACTIVE TAB is an underline + white text, always on, so you can
  //     tell where you are with the bar idle or with focus elsewhere.
  int target = expand ? line - FOCUS_START : -1;
  if (target >= 0 && highlightAlpha < .02f) { highlight = (float)target; highlightVel = 0; }
  highlightAlpha = anim_spring(highlightAlpha, target >= 0 ? 1.0f : 0.0f, dt, 24.0f);
  if (target >= 0)
    highlight = anim_spring2(&highlightVel, highlight, (float)target, dt, 24.0f);
  focusBar = anim_spring(focusBar, is_open && !popupIsOpen ? 1.0f : 0.0f, dt, 24.0f);
  for (int i = 0; i < NAV_MAX_DESTS; i++)
    animActive[i] = anim_spring(animActive[i],
                             i < nDests() && destOf(i) == dest ? 1.0f : 0.0f,
                             dt, 24.0f);
  highlight = anim_clamp(highlight, 0.0f, (float)(nDests() - 1));
  // Which cell shows its label: the focused tab while the bar has the D-pad
  // (none when focus is on the avatar, bell or Settings), else the active tab.
  int bar = is_open && !popupIsOpen;
  for (int i = 0; i < NAV_MAX_DESTS; i++) {
    int targetOpens = i < nDests() &&
      (bar ? (ehTab(line) && line - FOCUS_START == i)
             : destOf(i) == dest);
    opens[i] = anim_spring2(&opensVel[i], opens[i], targetOpens ? 1.0f : 0.0f, dt, 22.0f);
  }
}

static void pointerLine(int i, int b) {
  (void)b;
  if (i < 0 || i >= NAV_ITEMS || popupIsOpen) return;
  if (!is_open) menu_open();
  isOpenPointer = 1;
  line = i;
}
static void pointerCenter(int a, int b) {
  (void)a; (void)b;
  if (popupIsOpen) return;
  if (!is_open) menu_open();
  isOpenPointer = 1;
  if (!ehTab(line))
    line = focusDest(dest == MENU_SETTINGS ? MENU_START : dest);
}
static void pointerAbsorb(int a, int b) { (void)a; (void)b; }
static void pointerOutside(int a, int b) { (void)a; (void)b; menu_close(); }
static void pointerPopupLine(int i, int b) {
  (void)b;
  if (popupIsOpen && i >= 0 && i < popupLines()) popupLine = i;
}
static void pointerPopupClick(int i, int b) {
  (void)b;
  if (!popupIsOpen || i < 0 || i >= popupLines()) return;
  popupLine = i;
  SDL_Event e = {0};
  e.type = SDL_KEYDOWN;
  e.key.keysym.sym = SDLK_RETURN;
  menu_event(&e);
}

static void colorAvatar(const char *hex, float *r, float *g, float *b) {
  unsigned v;
  *r = 0.12f; *g = 0.53f; *b = 0.90f;
  if (!hex || hex[0] != '#' || strlen(hex) < 7 ||
      sscanf(hex + 1, "%6x", &v) != 1) return;
  *r = ((v >> 16) & 255) / 255.0f;
  *g = ((v >> 8) & 255) / 255.0f;
  *b = (v & 255) / 255.0f;
}

static void drawAvatar(const AccountProfile *p, float cx, float cy, float side) {
  GfxRect r = {cx - side * .5f, cy - side * .5f, side, side};
  GLuint tex = p && p->avatarUrl[0] ? tex_get(p->avatarUrl) : 0;
  if (tex) {
    gfx_tex_aspect_current = 1.0f;
    gfx_rect(r, tex, GFX_CARD, 0, 0, 0, .5f, 0, 0, 0, 1);
    gfx_tex_aspect_current = 0.0f;
  } else {
    float cr, cg, cb;
    char ini[4] = "?";
    colorAvatar(p ? p->colorHex : NULL, &cr, &cg, &cb);
    gfx_color(r, .5f, cr, cg, cb, 1);
    // No name to take an initial from: a person glyph, never a "?" (it read
    // as "something is wrong" on the 1.6 top bar).
    if (!p || !p->name_str[0]) {
      float g = side * .56f;
      gfx_icon((GfxRect){cx - g * .5f, cy - g * .5f, g, g}, "aj_user-round", 1, 1, 1, 1);
      return;
    }
    if (p && p->name_str[0]) {
      ini[0] = p->name_str[0]; ini[1] = 0;
      if ((unsigned char)ini[0] >= 0xC0 && p->name_str[1]) {
        ini[1] = p->name_str[1]; ini[2] = 0;
      }
    }
    TxtLine t = txt_line(TXT_CAPTION, ini, 255, 255, 255, 255);
    txt_draw(t, cx - t.w * .5f, cy - t.h * .5f);
  }
}

static void drawPopup(void) {
  int n = popupProfiles();
  float ar, ag, ab;
  int ink = settings_ink_focus();
  settings_accent(&ar, &ag, &ab);
  gfx_color((GfxRect){popX(), NAV_POP_Y, NAV_POP_W, popupHeight()},
          .085f, .115f, .120f, .130f, .98f);
  for (int i = 0; i < n + 1; i++) {
    float ry = NAV_POP_Y + 10.0f + NAV_POP_LINE_H * i;
    int focused = popupLine == i;
    if (focused)
      gfx_color((GfxRect){popX() + 10, ry + 2, NAV_POP_W - 20, 62},
              .18f, ar, ag, ab, 1);
    if (i == n) {
      gfx_color((GfxRect){popX() + 18, ry - 4, NAV_POP_W - 36, 1},
              0, 1, 1, 1, .13f);
      gfx_icon((GfxRect){popX() + 28, ry + 17, 32, 32},
                "menu_settings", focused ? ink / 255.0f : .84f,
                focused ? ink / 255.0f : .84f,
                focused ? ink / 255.0f : .84f, 1);
      TxtLine t = txt_line(TXT_BODY, "Manage profiles",
                             focused ? ink : 230, focused ? ink : 231,
                             focused ? ink : 233, 255);
      txt_draw(t, popX() + 78, ry + 18);
      continue;
    }
    const AccountProfile *p = profiles_item(i);
    int current = p && p->idx_ == profiles_active();
    drawAvatar(p, popX() + 48, ry + 34, 42);
    const char *name_str = p && p->name_str[0] ? p->name_str : "Main profile";
    TxtLine t = txt_line_cut(TXT_BODY, name_str,
                                focused ? ink : 242, focused ? ink : 242,
                                focused ? ink : 244, 255, NAV_POP_W - 130);
    txt_draw(t, popX() + 86, ry + (current ? 4 : 17));
    if (current) {
      TxtLine s = txt_line(TXT_CAPTION, "Current profile",
                             focused ? ink : 171, focused ? ink : 174,
                             focused ? ink : 180, 255);
      txt_draw(s, popX() + 86, ry + 36);
    } else if (p && p->hasPin) {
      TxtLine lock = txt_line(TXT_CAPTION, "PIN",
                                focused ? ink : 172, focused ? ink : 175,
                                focused ? ink : 180, 255);
      txt_draw(lock, popX() + NAV_POP_W - lock.w - 26, ry + 19);
    }
  }
}

// The clock, the bell and Settings: one capsule in 2.0, and the place alerts come out of
// (island.c draws them again inside of it while it is larger, without its own glass).
static Uint32 capsuleAt;
static GfxRect capsuleRect(void) {
  return (GfxRect){NAV3_CLOCK_RIGHT - 104.0f, NAV_Y + NAV_H * .5f - 34, settingsX() + 38.0f - (NAV3_CLOCK_RIGHT - 104.0f), 68};
}
static void drawCorner(int glass, float cy, float ar, float ag, float ab) {
  // Round buttons right of the capsule: bell (notifications) and Settings.
  // Focused = solid white circle with a dark icon. Settings' own screen
  // being up = the same accent underline the tabs use.
  {
    int new_ones = notices_n_new();
    float bf = animFocus[focusNotices()];
    GfxRect p = {noticesX() - 34, cy - 34, 68, 68};
    // Same frosted glass as the capsule, so the icon reads over bright art. In
    // 2.0 one capsule holds the clock, the bell and Settings, in that order.
    if (three()) {
      GfxRect all = capsuleRect();
      if (glass) {
        gfx_glass_top_draw(all, .5f);
        gfx_ring(all, .5f, 1.0f, 1, 1, 1, .10f);
      }
    } else {
      gfx_glass_top_draw(p, .5f);
      gfx_ring(p, .5f, 1.0f, 1, 1, 1, .10f);
    }
    if (bf > .01f) { button_light(p, bf, 1.0f); gfx_color(p, .5f, 1, 1, 1, .96f * bf); }
    float l = .82f + (.08f - .82f) * bf;
    // What is waiting shows its face (2.19.0): the bell comes back once it was seen.
    static float faces;
    static Uint32 facesAt;
    Uint32 nowF = SDL_GetTicks();
    char face[2][512];
    int nFaces = three() ? notices_new_posters(face, 2) : 0;
    if (nFaces && !tex_get_larg_any(face[0], 60.0f)) nFaces = 0;
    faces = nowF - facesAt > 400u ? (float)(nFaces > 0)
          : anim_spring(faces, nFaces > 0 ? 1.0f : 0.0f, (float)(nowF - facesAt) / 1000.0f, NV_SPRING_FOCUS);
    facesAt = nowF;
    if (faces < .99f) gfx_icon((GfxRect){noticesX() - 17, cy - 17, 34, 34}, "sino", l, l, l, 1.0f - faces);
    for (int i = nFaces - 1; i >= 0; i--) {
      GLuint t = tex_get_larg_any(face[i], 60.0f);
      GfxRect c = {noticesX() - 21 - 13.0f * i + (nFaces > 1 ? 6.0f : 0.0f), cy - 21, 42, 42};
      if (!t) continue;
      gfx_color(c, .5f, .07f, .07f, .08f, faces);
      gfx_tex_aspect_current = tex_aspect(face[i]);
      gfx_rect(c, t, GFX_PICTURE, 0, 0, 0, .5f, 0, 0, 0, faces * (i ? .75f : 1.0f));
      gfx_tex_aspect_current = 0;
      if (i) gfx_ring_outside(c, .5f, 0, 3, 1, 1, 1, .35f * faces);
      else   gfx_ring_outside(c, .5f, 0, 3, 1.0f - .95f * bf, .79f - .74f * bf, .56f - .51f * bf, faces);
    }
    if (new_ones > 0 && !nFaces && faces < .02f) {
      char nb[8];
      snprintf(nb, sizeof nb, new_ones > 9 ? "9+" : "%d", new_ones);
      TxtLine bt = txt_line(TXT_MINI, nb, 255, 255, 255, 255);
      float bw = bt.w + 14.0f < 26.0f ? 26.0f : bt.w + 14.0f;
      GfxRect br = {noticesX() + 6, cy - 32, bw, 26};
      gfx_color(br, .5f, .90f, .22f, .24f, 1);
      txt_draw(bt, br.x + (bw - bt.w) * .5f, br.y + (26.0f - bt.h) * .5f);
    }
  }
  {
    float sf = animFocus[focusSettings()];
    GfxRect p = {settingsX() - 34, cy - 34, 68, 68};
    // One frosted capsule for Settings AND the clock (1.8.0): bare digits were
    // unreadable over bright art, and a shadow behind them looked like a smudge.
    GfxRect both = {p.x, p.y, NAV_HOUR_RIGHT + 20.0f - p.x, p.h};
    if (!three()) {
      gfx_glass_top_draw(both, .5f);
      gfx_ring(both, .5f, 1.0f, 1, 1, 1, .10f);
    }
    if (sf > .01f) { button_light(p, sf, 1.0f); gfx_color(p, .5f, 1, 1, 1, .96f * sf); }
    float base = dest == MENU_SETTINGS ? 1.0f : .82f;
    float l = base + (.08f - base) * sf;
    gfx_icon((GfxRect){settingsX() - 18, cy - 18, 36, 36},
              "menu_settings", l, l, l, 1);
    if (dest == MENU_SETTINGS && sf < .5f)
      gfx_color((GfxRect){settingsX() - 16, cy + 26, 32, 4}, .5f, ar, ag, ab, 1);
  }
  time_t t = time(NULL);
  struct tm local;
  char hour[16] = "--:--";
  if (localtime_r(&t, &local)) strftime(hour, sizeof hour, "%H:%M", &local);
  TxtLine clock_ = txt_line(TXT_BODY, hour, 236, 238, 242, 255);
  txt_draw(clock_, (three() ? NAV3_CLOCK_RIGHT : NAV_HOUR_RIGHT) - clock_.w,
               cy - clock_.h * .5f);
}
int menu_capsule(GfxRect *r) {
  *r = capsuleRect();
  return three() && capsuleAt && SDL_GetTicks() - capsuleAt < 60u;
}
void menu_capsule_draw(float a) {
  float ar, ag, ab, before = gfx_opacity_group;
  if (a <= .004f) return;
  settings_accent(&ar, &ag, &ab);
  gfx_opacity_group = before * a;
  drawCorner(0, NAV_Y + NAV_H * .5f, ar, ag, ab);
  gfx_opacity_group = before;
}

void menu_draw(Uint32 now) {
  (void)now;
  float w = width();
  float x = barX();
  float cy = NAV_Y + NAV_H * .5f;
  float ar, ag, ab;
  settings_accent(&ar, &ag, &ab);
  gfx_glass_top_capture();

  // The profile menu takes the whole pointer. A click outside closes it without
  // passing through to the content or selecting another destination by
  // accident.
  if (pointer_active()) {
    if (is_open) pointer_target(0, 0, NV_SCREEN_W, NV_SCREEN_H,
                            popupIsOpen ? NULL : pointerOutside,
                            popupIsOpen ? pointerOutside : NULL, 0, 0);
    if (!popupIsOpen) {
      if (!noProfile())
        pointer_target(profileX() - 42, NAV_Y - 4, 84, NAV_H + 8,
                      pointerLine, NULL, FOCUS_PROFILE, 0);
      pointer_target(x, NAV_Y - 4, w, NAV_H + 8,
                    pointerCenter, pointerAbsorb, 0, 0);
      for (int i = 0; i < nDests(); i++)
        pointer_target(cellX(x, i), NAV_Y - 4, cellW(i), NAV_H + 8,
                      pointerLine, NULL, i + FOCUS_START, 0);
      pointer_target(noticesX() - 42, NAV_Y - 4, 84, NAV_H + 8,
                    pointerLine, NULL, focusNotices(), 0);
      if (corner)
        pointer_target(cornerX() - 42, NAV_Y - 4, 84, NAV_H + 8,
                      pointerLine, NULL, focusCorner(), 0);
      pointer_target(settingsX() - 42, NAV_Y - 4, 84, NAV_H + 8,
                    pointerLine, NULL, focusSettings(), 0);
    } else {
      // The popup's margin absorbs the click. In the gap between avatar and
      // popup, the pointer can cross the background without closing the list
      // before the choice.
      pointer_target(popX(), NAV_POP_Y, NAV_POP_W, popupHeight(),
                    NULL, NULL, 0, 0);
      for (int i = 0; i < popupLines(); i++)
        pointer_target(popX() + 10, NAV_POP_Y + 10 + i * NAV_POP_LINE_H,
                      NAV_POP_W - 20, NAV_POP_LINE_H,
                      pointerPopupLine, pointerPopupClick, i, 0);
    }
  }

  // Profile isolated on the left; focus draws a light background and the menu
  // is anchored below it, as in the reference interface.
  if (noProfile() && line == FOCUS_PROFILE) line = FOCUS_START;
  if (!noProfile() && is_open && line == FOCUS_PROFILE && !popupIsOpen)
    gfx_ring((GfxRect){profileX() - 34, cy - 34, 68, 68},
             .5f, 3.0f, ar, ag, ab, animFocus[FOCUS_PROFILE]);
  if (!noProfile()) drawAvatar(profiles_item_active(), profileX(), cy, NAV_AVATAR);
  if (popupIsOpen)
    gfx_ring((GfxRect){profileX() - 31, cy - 31, 62, 62},
             .5f, 2.0f, ar, ag, ab, 1);

  // The eyes stand where the words began, and look at the button the bar is on.
  if (three()) {
    if (is_open && !popupIsOpen)
      eyes_watch(ehTab(line) ? cellX(x, line - FOCUS_START) + cellW(line - FOCUS_START) * .5f
                 : line == focusSettings() ? settingsX() : line == focusNotices() ? noticesX() : cornerX(), cy);
    eyes_menu_draw(settings_content_x(), cy, notices_n_new());
  }
  GfxRect capsule = {x, NAV_Y, w, NAV_H};
  if (!three()) gfx_glass_top_draw(capsule, .5f);
  // BAR FOCUS: the glass gets brighter and the rim turns into a clear white
  // line, so it is obvious the D-pad is in the top bar and not in the rows.
  if (focusBar > .01f && !three())
    gfx_color(capsule, .5f, 1, 1, 1, .07f * focusBar);
  if (!three()) gfx_ring(capsule, .5f, 1.0f + 1.0f * focusBar, 1, 1, 1, .10f + .45f * focusBar);
  if (highlightAlpha > .01f) {
    // The pill glides between cells of different widths: interpolate the
    // left edge and the width of the two cells it is between.
    int a = (int)highlight, b = a + 1 < nDests() ? a + 1 : a;
    float t = highlight - (float)a;
    float px = cellX(x, a) + (cellX(x, b) - cellX(x, a)) * t;
    float pw = cellW(a) + (cellW(b) - cellW(a)) * t;
    GfxRect pil = {px + 2, NAV_Y + 6, pw - 4, NAV_H - 12};
    button_light(pil, highlightAlpha, 1.0f);
    gfx_color(pil, .5f, 1, 1, 1, .96f * highlightAlpha);
  }

  for (int i = 0; i < nDests(); i++) {
    float ix = cellX(x, i), cw = cellW(i);
    float f = animFocus[i + FOCUS_START];
    if (isOpenPointer && f > .01f && !(is_open && line == i + FOCUS_START))
      gfx_color((GfxRect){ix + 2, NAV_Y + 6, cw - 4, NAV_H - 12},
              .5f, 1, 1, 1, .08f * f);
    // Ink over the white pill goes dark; the active tab is full white,
    // the others dimmed grey.
    float aboutPill = 0.0f;
    if (highlightAlpha > .01f) {
      float d = highlight - (float)i;
      if (d < 0) d = -d;
      aboutPill = (d < 1.0f ? 1.0f - d : 0.0f) * highlightAlpha;
    }
    float active = animActive[i];
    float bright = .66f + .34f * active;
    float e = opens[i] < 0 ? 0 : opens[i] > 1 ? 1 : opens[i];
    // Icon + label, centred as one block; the label's share grows with e.
    float lw = labelW(i);
    if (three()) {
      TxtLine t = txt_line(TXT_CALLOUT, labelOf(i), 255, 255, 255, 255);
      float tx = ix + NAV_WORD_PAD, ty = cy - t.h * .5f;
      txt_draw_alpha(t, tx, ty, (.72f + .28f * active) * (1.0f - aboutPill));
      if (aboutPill > .01f)
        txt_draw_alpha(txt_line(TXT_CALLOUT, labelOf(i), 20, 20, 20, 255), tx, ty, aboutPill);
      if (active > .01f) {
        float uw = lw * (.4f + .6f * active);
        gfx_color((GfxRect){tx + (lw - uw) * .5f, NAV_Y + NAV_H - 14.0f, uw, 4.0f}, .5f,
                  ar, ag, ab, active * (1.0f - aboutPill));
      }
      continue;
    }
    float block = NAV_ICON + e * (NAV_LABEL_GAP + lw);
    float bx = ix + (cw - block) * .5f;
    float lum = bright + (.08f - bright) * aboutPill;
    gfx_icon((GfxRect){bx, cy - NAV_ICON * .5f, NAV_ICON, NAV_ICON},
              ICONS[indexReal(i)], lum, lum, lum, 1);
    if (e > .01f) {
      // TWO FIXED RASTERS, CROSSFADED (see ui notes: the text cache keys on
      // colour, so a per-frame colour would rasterize a new line every frame).
      const char *rot = labelOf(i);
      TxtLine t = txt_line(TXT_CALLOUT, rot, 255, 255, 255, 255);
      float tx = bx + NAV_ICON + NAV_LABEL_GAP, ty = cy - t.h * .5f;
      // Clip to the cell: the label slides out from under the icon.
      gfx_crop(ix, NAV_Y, cw - 10.0f, NAV_H);
      float aTxt = e * e;
      txt_draw_alpha(t, tx, ty, aTxt * bright * (1.0f - aboutPill));
      if (aboutPill > .01f) {
        TxtLine te = txt_line(TXT_CALLOUT, rot, 20, 20, 20, 255);
        txt_draw_alpha(te, tx, ty, aTxt * aboutPill);
      }
      gfx_no_crop();
    }
    // Active-tab mark: an accent bar exactly as wide as what the cell shows
    // (Roro, 2026-12-07): icon + label when the cell is open, the icon alone
    // when closed. It follows the same spring as the label, so it grows and
    // shrinks with the cell. It grows from the centre in on activation.
    if (active > .01f) {
      float uw = block * (.6f + .4f * active);
      float one = aboutPill > .5f ? .10f : 1.0f;
      gfx_color((GfxRect){bx + (block - uw) * .5f, NAV_Y + NAV_H - 12.0f, uw, 4.0f},
              .5f, ar * one + (1 - one) * .1f, ag * one + (1 - one) * .1f,
              ab * one + (1 - one) * .1f, active);
    }
  }

  // It comes and goes with the film in the corner.
  static float cornerK;
  static Uint32 cornerAt;
  Uint32 cornerNow = SDL_GetTicks();
  cornerK = cornerNow - cornerAt > 400u ? (float)corner
          : anim_spring(cornerK, (float)corner, (float)(cornerNow - cornerAt) / 1000.0f, NV_SPRING_FOCUS);
  cornerAt = cornerNow;
  if (cornerK > .01f) {
    float before = gfx_opacity_group;
    gfx_opacity_group = before * cornerK;
    float f = corner ? animFocus[focusCorner()] : 0.0f, l = .92f + (.08f - .92f) * f;
    GfxRect p = {cornerX() - 34, cy - 34, 68, 68};
    gfx_glass_top_draw(p, .5f);
    gfx_ring(p, .5f, 1.0f, 1, 1, 1, .10f);
    if (f > .01f) { button_light(p, f, 1.0f); gfx_color(p, .5f, 1, 1, 1, .96f * f); }
    gfx_icon((GfxRect){cornerX() - 13, cy - 15, 30, 30}, "plr_play_fill", l, l, l, 1);
    gfx_opacity_group = before;
  }

  drawCorner(1, cy, ar, ag, ab);
  capsuleAt = SDL_GetTicks();

  if (popupIsOpen) drawPopup();
}
