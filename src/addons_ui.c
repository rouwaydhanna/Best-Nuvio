#include "addons_ui.h"
#include "addons.h"
#include "plugins.h"
#include "profiles.h"
#include "keyboard.h"
#include "settings.h"
#include "anim.h"
#include "gfx.h"
#include "layout.h"
#include "qr.h"
#include "sync.h"
#include "text.h"
#include "lang.h"
#include "rows.h"
#include "trakt.h"
#include "cat_order.h"
#include "collections.h"
#include "discovery.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

// The same destination used by the Enhanced webOS Addons screen. The account on
// the phone is what changes the list and the order; the TV just pulls the result.
#define ADDONS_PHONE_URL "https://nuvio.tv/account?tab=addons"
#define PANEL_X 520.0f
#define PANEL_W 880.0f
#define BUTTON_H 132.0f
#define QR_MARGIN 4
#define QR_SIZE 392.0f

static int focus, quit, qrIsOpen, reorderIsOpen;
static int modePlugins;
static int reorderList[ROW_MAX], reorderN, reorderFocus, reorderTop, reorderAction;
static unsigned reorderRev;
static unsigned reorderCatRev, reorderColRev;
static char reorderKey[ROW_KEY];
static char feedbackPlugins[160];
static const char *ALPHABET_URL =
  "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789:/._-?&=%";
static float animFocus[PLUGIN_REPO_MAX+4];
static GLuint texQr;
static const char *urlPhone(void) {
  return ADDONS_PHONE_URL;
}

static void prepareQr(void) {
  Qr q;
  unsigned char *px;
  int x, y, side;
  if (texQr || !qr_generate(&q, urlPhone())) return;
  side = q.side + QR_MARGIN * 2;
  px = malloc((size_t)side * side * 3);
  if (!px) return;
  memset(px, 255, (size_t)side * side * 3);
  for (y = 0; y < q.side; ++y)
    for (x = 0; x < q.side; ++x)
      if (qr_module(&q, x, y)) {
        size_t p = ((size_t)(y + QR_MARGIN) * side + x + QR_MARGIN) * 3;
        px[p] = px[p + 1] = px[p + 2] = 0;
      }
  glGenTextures(1, &texQr);
  glBindTexture(GL_TEXTURE_2D, texQr);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, side, side, 0, GL_RGB,
               GL_UNSIGNED_BYTE, px);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  gfx_tex_forget(0); // the bind was done outside gfx_rect
  free(px);
}

void addons_ui_open(void) {
  modePlugins = 0;
  if (texQr) { glDeleteTextures(1, &texQr); texQr = 0; }
  focus = 0;
  quit = qrIsOpen = reorderIsOpen = 0;
  reorderN = reorderFocus = reorderTop = 0;
  reorderRev = ~0u;
  reorderCatRev = reorderColRev = ~0u;
  reorderKey[0] = 0;
  feedbackPlugins[0] = 0;
  memset(animFocus,0,sizeof animFocus);
}

void addons_ui_open_plugins(void) {
  addons_ui_open(); modePlugins = 1;
  plugins_local_profile(profiles_owner(),profiles_active_plugins());
}

int addons_ui_wants_quit(void) {
  int v = quit;
  quit = 0;
  return v;
}

int addons_ui_modal_is_open(void) { return qrIsOpen || (modePlugins && keyboard_is_open()); }
int addons_ui_reorder_total(void) { return reorderN; }
int addons_ui_reorder_contains(const char *key2) {
  if (!key2 || !*key2) return 0;
  for (int i = 0; i < reorderN; i++)
    if (!strcmp(row_key(reorderList[i]), key2)) return 1;
  return 0;
}

static int reorderXperience(int line) {
  const char *key2 = row_key(line);
  const char *addon = row_line_addon(line);
  return !strncasecmp(key2, "app.xperience.", sizeof("app.xperience.") - 1) ||
         !strncasecmp(key2, "xperience_", sizeof("xperience_") - 1) ||
         !strncasecmp(addon, "Xperience", sizeof("Xperience") - 1);
}

static int reorderIncluded(int line) {
  const char *key2 = row_key(line);
  int origin = row_line_origin(line);
  if (origin == ROW_ORIGIN_APP) return 0;
  if (origin == ROW_ORIGIN_COLLECTION) return col_has_key_group(key2);
  if (row_eh_trakt(key2)) return trakt_active() || row_on_local(key2);
  if (row_on_local(key2) || cat_order_selected(key2)) return 1;
  // Xperience publishes hundreds of optional rows in the manifest. Those not
  // chosen on the site are not part of the Home or of this list. The other
  // addons keep offering their catalogs for activation here on the TV.
  if (reorderXperience(line))
    return !cat_order_has_config() && !col_has_account() &&
           row_line_in_home(line);
  return row_line_view(line) && row_line_addon(line)[0];
}

static int reorderOff(int line);

static void reorderBuild(int preserve) {
  int i, n = row_n();
  reorderN = 0;
  for (i = 0; i < n && reorderN < ROW_MAX; i++)
    if (reorderIncluded(i)) reorderList[reorderN++] = i;
  if (preserve && reorderKey[0])
    for (i = 0; i < reorderN; i++)
      if (!strcmp(row_key(reorderList[i]), reorderKey)) {
        reorderFocus = i + 1; break;
      }
  if (reorderFocus > reorderN) reorderFocus = reorderN;
  if (reorderFocus > 0 && reorderFocus - 1 < reorderTop) reorderTop = reorderFocus - 1;
  if (reorderFocus > reorderTop + 4) reorderTop = reorderFocus - 4;
  if (reorderTop > reorderN - 4) reorderTop = reorderN > 4 ? reorderN - 4 : 0;
  snprintf(reorderKey, sizeof reorderKey, "%s",
           reorderFocus > 0 ? row_key(reorderList[reorderFocus - 1]) : "");
  reorderRev = row_revision();
  reorderCatRev = cat_order_revision();
  reorderColRev = col_revision();
}

static void reorderReact(void) {
  int i, watched2 = 0, limit = row_limit();
  desc_rebuild_rows();
  for (i = 0; i < reorderN && watched2 < limit; i++) {
    int line = reorderList[i];
    if (reorderOff(line)) continue;
    watched2++;
    if (!row_line_in_home(line) &&
        (row_line_view(line) || row_line_origin(line) == ROW_ORIGIN_CATALOG)) {
      desc_repeat();
      break;
    }
  }
}

static void reorderMove(int direction) {
  int target, current;
  if (reorderFocus < 1 || reorderFocus + direction < 1 ||
      reorderFocus + direction > reorderN) return;
  current = reorderList[reorderFocus - 1];
  target = reorderList[reorderFocus - 1 + direction];
  row_swap_positions(current, target);
  reorderFocus += direction;
  reorderBuild(0);
  reorderReact();
}

static int reorderOff(int line) {
  const char *key2 = row_key(line);
  if (row_eh_trakt(key2)) return !row_on_local(key2);
  if (row_line_origin(line) == ROW_ORIGIN_CATALOG &&
      (cat_order_has_config() || col_has_account()) &&
      !cat_order_selected(key2) && !row_on_local(key2)) return 1;
  return row_line_hidden(line) ||
         (cat_order_hidden(key2, key2) && !row_on_local(key2));
}

static void reorderToggle(void) {
  int i, line;
  char key2[ROW_KEY];
  if (reorderFocus < 1 || reorderFocus > reorderN) return;
  line = reorderList[reorderFocus - 1];
  snprintf(key2, sizeof key2, "%s", row_key(line));
  if (reorderOff(line)) row_add(line, NULL);
  else row_remove(line);
  reorderBuild(0);
  for (i = 0; i < reorderN; i++)
    if (!strcmp(row_key(reorderList[i]), key2)) { reorderFocus = i + 1; break; }
  snprintf(reorderKey, sizeof reorderKey, "%s",
           reorderFocus > 0 ? row_key(reorderList[reorderFocus - 1]) : "");
  reorderReact();
}

static void reorderEvent(const SDL_Event *e) {
  SDL_Keycode k = e->key.keysym.sym;
  if (k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE ||
      k == SDLK_DELETE || e->key.keysym.scancode == NV_SCANCODE_BACK) {
    reorderIsOpen = 0;
    return;
  }
  if (k == SDLK_UP && reorderFocus > 0) reorderFocus--;
  else if (k == SDLK_DOWN && reorderFocus < reorderN) reorderFocus++;
  else if (k == SDLK_PAGEUP) { reorderFocus -= 4; if (reorderFocus < 0) reorderFocus = 0; }
  else if (k == SDLK_PAGEDOWN) {
    reorderFocus += 4; if (reorderFocus > reorderN) reorderFocus = reorderN;
  }
  else if (reorderFocus == 0 && (k == SDLK_LEFT || k == SDLK_RIGHT)) {
    int current = row_limit();
    int new_one = current + (k == SDLK_RIGHT ? 1 : -1);
    if (new_one >= ROW_LIMIT_MIN && new_one <= ROW_LIMIT_MAX) {
      row_set_limit(new_one);
      reorderReact();
    }
  }
  else if (reorderFocus > 0 && k == SDLK_LEFT && reorderAction > 0) reorderAction--;
  else if (reorderFocus > 0 && k == SDLK_RIGHT && reorderAction < 2) reorderAction++;
  else if (!e->key.repeat && (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE)) {
    if (reorderFocus > 0) {
      if (reorderAction == 2) reorderToggle();
      else reorderMove(reorderAction == 0 ? -1 : 1);
    }
  }
  if (reorderFocus > 0 && reorderFocus - 1 < reorderTop) reorderTop = reorderFocus - 1;
  if (reorderFocus > reorderTop + 4) reorderTop = reorderFocus - 4;
  snprintf(reorderKey, sizeof reorderKey, "%s",
           reorderFocus > 0 ? row_key(reorderList[reorderFocus - 1]) : "");
}

void addons_ui_event(const SDL_Event *e) {
  SDL_Keycode k;
  if(modePlugins && keyboard_is_open()) {keyboard_event(e);return;}
  if (e->type != SDL_KEYDOWN) return;
  if (reorderIsOpen) { reorderEvent(e); return; }
  if (e->key.repeat) return;
  k = e->key.keysym.sym;
  if (qrIsOpen) {
    if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE ||
        k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE ||
        k == SDLK_DELETE || e->key.keysym.scancode == NV_SCANCODE_BACK) {
      qrIsOpen = 0;
      // When coming back from the phone, updates the list and the order without restarting the app.
      sync_start();
    }
    return;
  }
  switch (k) {
    case SDLK_UP: if (focus) --focus; else quit = 1; break;
    case SDLK_DOWN:
      if(focus < (modePlugins ? plugins_n()+3 : 2)) ++focus;
      break;
    case SDLK_RIGHT:
      if(modePlugins && focus>=4) {
        PluginRepo list[PLUGIN_REPO_MAX];
        int n=plugins_copy_list(list,PLUGIN_REPO_MAX);
        if(focus-4<n && plugins_remove_local(list[focus-4].url)) {
          snprintf(feedbackPlugins,sizeof feedbackPlugins,
                   "Local repository removed from this TV.");
          if(focus>plugins_n()+3) focus=plugins_n()+3;
        }
      }
      break;
    case SDLK_RETURN: case SDLK_KP_ENTER: case SDLK_SPACE:
      if (modePlugins && focus == 0) {
        keyboard_open_with("Add repository",
          "Type the manifest's HTTPS URL. A physical keyboard also works.",
          220,ALPHABET_URL,NULL);
      }
      else if (modePlugins && focus == 1)
        plugins_set_global(!plugins_global_active());
      else if (modePlugins && focus == 2)
        plugins_set_grouping(!plugins_grouped());
      else if (modePlugins && focus == 3) sync_start();
      else if (modePlugins) {
        PluginRepo list[PLUGIN_REPO_MAX];
        int n=plugins_copy_list(list,PLUGIN_REPO_MAX);
        if(focus-4<n && focus>=4) {
          if(plugins_add_local(list[focus-4].url))
            snprintf(feedbackPlugins,sizeof feedbackPlugins,
                     "Repository enabled on this TV for source search.");
          else snprintf(feedbackPlugins,sizeof feedbackPlugins,
                        "Couldn't enable this repository.");
        }
      }
      else if (focus == 0) { prepareQr(); qrIsOpen = 1; }
      else if (focus == 1) {
        reorderIsOpen = 1; reorderFocus = 1; reorderTop = 0; reorderAction = 1;
        reorderBuild(0);
      }
      else sync_start();
      break;
    case SDLK_AC_BACK: case SDLK_ESCAPE: case SDLK_BACKSPACE:
    case SDLK_DELETE: quit = 1; break;
    default: break;
  }
  if (e->key.keysym.scancode == NV_SCANCODE_BACK) quit = 1;
}

void addons_ui_update(float dt, Uint32 now) {
  int i;
  if (reorderIsOpen && (row_revision() != reorderRev ||
      cat_order_revision() != reorderCatRev || col_revision() != reorderColRev))
    reorderBuild(1);
  if(modePlugins) {
    keyboard_update(dt,now);
    if(keyboard_result()==KEYBOARD_READY) {
      if(plugins_add_local(keyboard_text()))
        snprintf(feedbackPlugins,sizeof feedbackPlugins,
                 "Repository added on this TV. Open a title to search for sources.");
      else snprintf(feedbackPlugins,sizeof feedbackPlugins,
                    "Use a valid HTTPS URL and sign in to your account.");
    }
  }
  for (i = 0; i < PLUGIN_REPO_MAX+4; ++i)
    animFocus[i] = anim_spring(animFocus[i], !qrIsOpen && !reorderIsOpen && i == focus ? 1.0f : 0.0f,
                            dt, NV_SPRING_FOCUS);
}

static void center(TxtStyle style, const char *s, int color, float y) {
  TxtLine l = txt_line(style, s, color, color, color, 255);
  txt_draw(l, (NV_SCREEN_W - l.w) * 0.5f, y);
}

static void button(int i, float y, const char *title_text, const char *sub,
                  const char *icon, const char *tail) {
  float f = animFocus[i], ar, ag, ab;
  int inkF = settings_ink_focus();
  float c = (242.0f + ((float)inkF - 242.0f) * f) / 255.0f;
  GfxRect r = { PANEL_X, y, PANEL_W, BUTTON_H };
  gfx_color(r, 0.16f, 0.17f, 0.17f, 0.17f, 0.94f);
  if (f > 0.01f) {
    settings_accent(&ar, &ag, &ab);
    gfx_color(r, 0.16f, ar, ag, ab, f);
  }
  if (!strcmp(icon, "aj_rows-3"))
    gfx_icon((GfxRect){r.x + 43.0f, y + 42.0f, 48.0f, 48.0f},
              icon, c, c, c, 1.0f);
  else
    txt_draw_ink(TXT_TITLE3, icon, 0.0f, 242, inkF, f, r.x + 34.0f, y + 33.0f, 1.0f);
  txt_draw_ink(TXT_CALLOUT, title_text, 0.0f, 242, inkF, f, r.x + 132.0f, y + 21.0f, 1.0f);
  txt_draw_ink(TXT_CAPTION, sub, r.w - 200.0f, 169, settings_ink_focus2(), f,
               r.x + 132.0f, y + 69.0f, 1.0f);
  { TxtLine l = txt_line(TXT_HEADLINE, tail, 242, 242, 242, 255);
    txt_draw_ink(TXT_HEADLINE, tail, 0.0f, 242, inkF, f, r.x + r.w - 40.0f - l.w, y + 44.0f, 1.0f); }
}

static void optionPlugin(int i,float y,const char *title_text,const char *sub,
                        const char *value) {
  float f=animFocus[i],ar,ag,ab;
  GfxRect r={PANEL_X,y,PANEL_W,91.0f};
  int inkF=settings_ink_focus();
  gfx_color(r,0.16f,0.17f,0.17f,0.17f,0.94f);
  if(f>0.01f) { settings_accent(&ar,&ag,&ab); gfx_color(r,0.16f,ar,ag,ab,f); }
  txt_draw_ink(TXT_CALLOUT,title_text,0.0f,239,inkF,f,r.x+28,y+8,1.0f);
  txt_draw_ink(TXT_CAPTION,sub,620.0f,158,settings_ink_focus2(),f,r.x+28,y+50,1.0f);
  { TxtLine v=txt_line(TXT_BODY,value,239,239,239,255);
    txt_draw_ink(TXT_BODY,value,0.0f,239,inkF,f,r.x+r.w-v.w-27,y+24,1.0f); }
}

static void reorderActionDraw(GfxRect r, const char *label2, int selected,
                              int available, int green) {
  float ar, ag, ab;
  int c = available ? (green ? 106 : 218) : 98;
  settings_accent(&ar, &ag, &ab);
  gfx_color(r, 0.22f, 0.15f, 0.15f, 0.15f, 1);
  if (selected) {
    gfx_ring(r, 0.22f, 2.5f, ar, ag, ab, 1);
    c = available ? 255 : 130;
  }
  { TxtLine t = txt_line(TXT_BODY, label2, c, green && !selected ? 184 : c,
                          green && !selected ? 103 : c, 255);
    txt_draw(t, r.x + (r.w - t.w) * 0.5f, r.y + 17); }
}

static void reorderDraw(void) {
  int p, first = reorderTop, last = reorderTop + 4;
  char text[160];
  float ar, ag, ab;
  settings_accent(&ar, &ag, &ab);
  txt_draw(txt_line(TXT_TITLE2, "Reorder Home", 255,255,255,255), 96, 71);
  txt_draw(txt_line(TXT_BODY,
    "Arrange catalogs and collections for this profile's Home on this TV.",
    174,174,174,255), 99, 150);
  { GfxRect limit = { 1445, 183, 379, 68 };
    gfx_color(limit, 0.22f, 0.15f, 0.15f, 0.15f, 1);
    if (reorderFocus == 0) gfx_ring(limit, 0.22f, 2.5f, ar, ag, ab, 1);
    snprintf(text, sizeof text, i18n("‹  Home limit: %d  ›"), row_limit());
    { TxtLine t = txt_line(TXT_CAPTION, text, 224,224,224,255);
      txt_draw(t, limit.x + (limit.w - t.w) * 0.5f, limit.y + 16); }
  }
  if (!reorderN) {
    center(TXT_BODY, "No catalog or collection selected for Home.", 168, 508);
    center(TXT_CAPTION, "Back  Addons", 128, 1014);
    return;
  }
  snprintf(text, sizeof text, "%d–%d de %d", first + 1,
           reorderN < last ? reorderN : last, reorderN);
  txt_draw(txt_line(TXT_CAPTION, text, 155,155,155,255), 100, 224);
  if (last > reorderN) last = reorderN;
  for (p = first; p < last; p++) {
    int line = reorderList[p];
    int state = reorderOff(line) ? ROW_OUTSIDE :
                 (row_line_in_home(line) || p < row_limit()
                    ? ROW_IN_HOME : ROW_IN_QUEUE);
    int focused = reorderFocus == p + 1;
    float y = 282.0f + (p - first) * 174.0f;
    GfxRect card = { 96, y, 1728, 156 };
    char info[256];
    const char *origin = row_line_origin(line) == ROW_ORIGIN_COLLECTION ?
                         "Collection" : "Catalog";
    const char *addon = row_line_addon(line);
    const char *content = row_line_content(line);
    gfx_color(card, 0.13f, focused ? 0.18f : 0.15f,
            focused ? 0.17f : 0.15f, focused ? 0.15f : 0.15f, 1);
    if (focused) gfx_ring(card, 0.13f, 2.0f, ar, ag, ab, 0.9f);
    txt_draw(txt_line_cut(TXT_CALLOUT, row_title(line),
                243,243,243,255,1240), 132, y + 19);
    if (addon && *addon)
      snprintf(info, sizeof info, "%s · %s%s%s", origin, addon,
               content && *content ? " · " : "", content ? content : "");
    else snprintf(info, sizeof info, "%s%s%s", origin,
                  content && *content ? " · " : "", content ? content : "");
    txt_draw(txt_line_cut(TXT_CAPTION, info, 159,159,159,255,1250),
                132, y + 62);
    { const char *label2 = state == ROW_IN_HOME ? "On Home" :
                           state == ROW_IN_QUEUE ? "Queued" : "Not on Home";
      int cr = state == ROW_OUTSIDE ? 201 : 113;
      int cg = state == ROW_OUTSIDE ? 102 : 197;
      int cb = state == ROW_OUTSIDE ? 120 : 132;
      txt_draw(txt_line(TXT_CAPTION, label2, cr,cg,cb,255), 132, y + 105);
    }
    reorderActionDraw((GfxRect){1461,y+46,76,65}, "↑",
                      focused && reorderAction == 0, p > 0, 0);
    reorderActionDraw((GfxRect){1552,y+46,76,65}, "↓",
                      focused && reorderAction == 1, p + 1 < reorderN, 0);
    reorderActionDraw((GfxRect){1642,y+46,148,65},
                      state == ROW_OUTSIDE ? "Enable" : "Disable",
                      focused && reorderAction == 2, 1, state == ROW_OUTSIDE);
  }
  center(TXT_CAPTION,
    "↑ ↓ choose  ·  ← → select action or change limit  ·  OK confirm  ·  Back Addons",
    135, 1015);
}

void addons_ui_draw(Uint32 now) {
  char count[80];
  const char *state;
  (void)now;
  { GfxRect screen = { 0, 0, NV_SCREEN_W, NV_SCREEN_H };
    gfx_color(screen, 0, NV_COLOR_BG_R, NV_COLOR_BG_G, NV_COLOR_BG_B, 1); }
  if (reorderIsOpen) { reorderDraw(); return; }
  center(TXT_TITLE2, modePlugins ? "Plugins" : "Add-ons", 255,
         modePlugins?125:201);
  center(TXT_BODY, modePlugins ? "Source repositories linked to your account." :
         "Manage addons from your phone and arrange the Home on this TV.", 182,
         modePlugins?207:284);
  if (modePlugins) snprintf(count, sizeof count, i18n("%d repositories · %d enabled"),
                             plugins_n(),plugins_active());
  else snprintf(count, sizeof count, i18n("%d linked addons"), addons_n());
  center(TXT_CAPTION, count, 144, modePlugins?248:354);
  state = sync_state() == SYNC_RUNNING ? "Updating account…" :
           sync_state() == SYNC_FAILED ? "Could not update. Try again." :
           modePlugins ? (feedbackPlugins[0]?feedbackPlugins:
                          "Add a URL on this TV or sync the same account.") :
           "Add-ons are synced with your account.";
  center(TXT_CAPTION, state, 122, modePlugins?290:393);
  if (modePlugins) {
    PluginRepo list[PLUGIN_REPO_MAX];
    int n=plugins_copy_list(list,PLUGIN_REPO_MAX);
    int i,first=focus>=5?focus-5:0;
    int shown=n-first<2?n-first:2;
    if(shown<0) shown=0;
    button(0,335,"Add repository",
          "JavaScript providers manifest URL","+","›");
    optionPlugin(1,480,"Enable plugin providers globally",
      "Include plugins when searching for playback sources",
      plugins_global_active()?"On":"Off");
    optionPlugin(2,582,"Group providers by repository",
      "Show one name per repository in the source list",
      plugins_grouped()?"On":"Off");
    optionPlugin(3,684,sync_state()==SYNC_RUNNING?"Updating…":"Update plugins",
      "Fetch account changes","›");
    { char section[80];
      snprintf(section,sizeof section,i18n("Repositories (%d)"),n);
      center(TXT_BODY,section,224,795); }
    for(i=0;i<shown;i++) {
      float y=835.0f+i*86.0f;
      GfxRect r={PANEL_X,y,PANEL_W,77.0f};
      PluginRepo *p=&list[first+i];
      const char *name_str=p->name_str[0]?p->name_str:"Repository";
      int local=plugins_eh_local(p->url);
      TxtLine t,u;
      char detail[820];
      gfx_color(r,0.15f,0.17f,0.17f,0.17f,0.96f);
      if(animFocus[first+i+4]>0.01f) {
        float ar,ag,ab;
        settings_accent(&ar,&ag,&ab);
        gfx_color(r,0.15f,ar,ag,ab,animFocus[first+i+4]*0.8f);
      }
      t=txt_line_cut(TXT_CALLOUT,name_str,p->active?234:144,
                        p->active?234:144,p->active?234:144,255,700);
      txt_draw(t,r.x+28,y+9);
      snprintf(detail,sizeof detail,"%s · %s",
               i18n(!strcmp(p->kind,"EXTERNAL_DEX")?"Android code not supported":
               local?"Active on this TV · → remove":
               !p->active?"Disabled · OK to enable":
               strcmp(p->kind,"NUVIO_JS")?"Unknown type · OK to enable":"Active via account"),
               p->url);
      u=txt_line_cut(TXT_CAPTION,detail,135,135,135,255,800);
      txt_draw(u,r.x+28,y+47);
    }
    if(n>2) {
      char page[80];
      snprintf(page,sizeof page,"%d–%d de %d",first+1,
               first+shown,n);
      center(TXT_CAPTION,page,150,1010);
    } else if(!n) {
      center(TXT_BODY,"No plugins linked to this profile.",155,850);
    }
    return;
  }
  button(0, 460, "Manage from your phone",
        "Scan the QR to install, remove or reorder add-ons", "QR", "›");
  button(1, 610, "Reorder Home",
        "Arrange catalogs and collections on this TV's Home", "aj_rows-3", "›");
  button(2, 760, sync_state() == SYNC_RUNNING ? "Updating…" : "Update addons",
        "Check for changes made on your phone", "↻", "›");
  center(TXT_CAPTION, "Back  Settings", 125, 993);
}

void addons_ui_modal_draw(Uint32 now) {
  GfxRect bg = { 0, 0, NV_SCREEN_W, NV_SCREEN_H };
  GfxRect card = { 485, 168, 950, 744 };
  GfxRect qr_bg = { (NV_SCREEN_W - QR_SIZE - 28) * 0.5f, 331,
                      QR_SIZE + 28, QR_SIZE + 28 };
  GfxRect qr = { (NV_SCREEN_W - QR_SIZE) * 0.5f, 345,
                 QR_SIZE, QR_SIZE };
  if(modePlugins && keyboard_is_open()) {keyboard_draw(now);return;}
  (void)now;
  gfx_color(bg, 0, 0, 0, 0, 0.68f);
  gfx_color(card, 0.07f, NV_COLOR_BG_R, NV_COLOR_BG_G, NV_COLOR_BG_B, 1);
  center(TXT_HEADLINE,"Manage addons from your phone",255,218);
  center(TXT_CAPTION,"Scan to open your account and reorder your add-ons.",185,286);
  prepareQr();
  if (texQr) {
    gfx_color(qr_bg, 0.05f, 1, 1, 1, 1);
    gfx_tex_aspect_current = 0.0f;
    gfx_rect(qr, texQr, GFX_SNAP, 0, 0, 0, 0, 0, 0, 0, 1);
  } else {
    center(TXT_BODY, "Could not generate the QR code.", 235, 515);
  }
  center(TXT_CAPTION, urlPhone(), 167, 762);
  center(TXT_CAPTION, "OK or Back to close and refresh", 176, 820);
}
