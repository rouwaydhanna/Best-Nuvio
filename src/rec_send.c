// See rec_send.h for why these screens left ctxmenu.c.
//
// THREE SCREENS IN THE SAME FRAME, and not three modules: "Para quem?" (To
// whom?), "O que dizer?" (What to say?) and "Amigos" (Friends) have the same
// box, the same focus, the same Back and the same scrollable list. What changes
// between them is the list of rows and the header.
//
// THE KEYBOARD DOESN'T LIVE HERE. Typing the code opens keyboard.c on top of
// this modal, and this modal only reads the result — the same contract the
// rest of the app uses for stacked layers.
#include "rec_send.h"
#include "recommend.h"
#include "keyboard.h"
#include "gfx.h"
#include "text.h"
#include "anim.h"
#include "layout.h"
#include "settings.h"
#include "lang.h"
#include "tex_cache.h"
#include "hero_art.h"
#include "buttons.h"
#include <stdio.h>
#include <string.h>

// WIDER THAN THE CONTEXT MENU (720), and the difference has a measurement
// behind it: the six boxes of the pairing code need 646px to fit legibly at
// three meters, and inside 720 with 44 of inset on both sides only 632 were
// left. Shrinking the character box to fit would undo the only reason the
// screen exists.
#define RE_W        860.0f
#define RE_PAD       48.0f
// THE ROW IS THE APP'S PRIMARY BUTTON (buttons.h), the same 72 px pill as the
// poster menu, the watched menu and the sources sheet. Here it was a 86 px
// glass card with radius 14 — the owner (23/09/2026): "o accent nao esta no
// mesmo estilo dos outros menus" (the accent isn't in the same style as the
// other menus).
#define RE_LINE     BUTTON_H_PRIMARY
#define RE_GAP       BUTTON_GAP
#define RE_FOOTER    70.0f
#define RE_WINDOW     5        // visible rows before the list scrolls
#define RE_INNER  (RE_W - RE_PAD * 2.0f)

// Box for one character of the code. See the same decision in keyboard.c: split
// per character so it can be DICTATED over the phone without miscounting letters.
#define RE_COD_W     96.0f
#define RE_COD_H    116.0f
#define RE_COD_GAP   14.0f

// TITLE LOGO, never the poster: the horizontal art identifies the work without
// repeating the cover the owner already saw on the previous screen. It enters in
// the typographic place of the work's name; at the message step it sits below
// the recipient's name.
#define RE_LOGO_W   280.0f
#define RE_LOGO_H    64.0f
#define RE_LOGO_CAB 184.0f

enum { RE_PAGE_CONTACTS = 0, RE_PAGE_MODELS, RE_PAGE_FRIENDS };

static int   is_open, page, focus, top;
static float anim;
static int   hasItem;              // 0 when it opened straight on the friends screen
static int   backToContacts;    // "Amigos" (Friends) came from inside the send flow
static CatItem item;               // COPIA; ver rec_send.h
static RecContact ctts[REC_CONTACTS_MAX];
static int   nCtts;
static char  targetId[96], targetName[64];
static char  notice[192];
static Uint32 closeEm;
static int   confirmingRemove = -1;   // index of the contact to remove, or -1
// FOCUS SPRING PER ROW, like focusAnim in ctxmenu.c: the fill enters the
// highlight in ~120 ms instead of jumping. One slot per possible row.
#define RE_MAXL (REC_CONTACTS_MAX + 2)
static float focusAnim[RE_MAXL];

static int keyOk(SDL_Keycode k) {
  return k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE;
}

static void reloadContacts(void) {
  nCtts = recommend_contacts(ctts, REC_CONTACTS_MAX);
}

int rec_send_is_open(void) { return is_open; }

static void openCommon(void) {
  is_open = 1;
  focus = 0; top = 0;
  targetId[0] = 0; targetName[0] = 0;
  notice[0] = 0; closeEm = 0;
  confirmingRemove = -1;
  memset(focusAnim, 0, sizeof focusAnim);
  reloadContacts();
  // The list is already on the device (recommend.c keeps it from the last
  // cycle); the parallel request is for the case where a friend joined since the
  // last 60 s probe.
  recommend_request_now();
  recommend_send_clear();
  recommend_link_clear();
  recommend_trakt_clear();
}

int rec_send_open(const CatItem *ci) {
  if (!recommend_active() || !ci || !ci->imdb[0]) return 0;
  item = *ci;
  hasItem = 1;
  backToContacts = 0;
  page = RE_PAGE_CONTACTS;
  openCommon();
  return 1;
}

int rec_send_open_friends(void) {
  if (!recommend_active()) return 0;
  memset(&item, 0, sizeof item);
  hasItem = 0;
  backToContacts = 0;
  page = RE_PAGE_FRIENDS;
  openCommon();
  return 1;
}

// --- ROWS OF EACH PAGE -------------------------------------------------------
//
// ONE FUNCTION TO COUNT AND ONE TO LABEL, and both the drawing and the event
// use both. While this was in ctxmenu.c the count lived in one `switch` and the
// label in another, and the extra "Adicionar um amigo" (Add a friend) row would
// have had to be remembered in both.

// On the contacts screen the LAST row is always "Adicionar um amigo" (Add a
// friend) — including (and especially) when the list is empty. A screen that
// only says "there is nobody" is a closed door.
static int nLines(void) {
  if (page == RE_PAGE_CONTACTS) return nCtts + 1;
  if (page == RE_PAGE_MODELS)  return REC_MODELS;
  return 2 + nCtts;   // search on Trakt, type a code, and each contact
}

static const char *label2(int i) {
  static char buf[160];
  if (page == RE_PAGE_CONTACTS)
    return (i >= 0 && i < nCtts) ? ctts[i].name_str : "Add a friend";
  if (page == RE_PAGE_MODELS) {
    const char *m = recommend_model(i);
    return m ? m : "";
  }
  if (i == 0) return "Look for Trakt friends now";
  if (i == 1) return "Type a friend's code";
  if (i - 2 >= nCtts) return "";
  if (confirmingRemove == i - 2) {
    // TWO CONFIRMATIONS TO DELETE, and the second is the row itself: a distracted
    // OK on a list of names can't undo a link that cost a code dictated over the
    // phone. The server deletes BOTH sides.
    snprintf(buf, sizeof buf, i18n("Remove %s? OK confirms"), ctts[i - 2].name_str);
    return buf;
  }
  return ctts[i - 2].name_str;
}

static void adjustWindow(void) {
  int n = nLines();
  if (focus < 0) focus = 0;
  if (focus >= n) focus = n > 0 ? n - 1 : 0;
  if (focus < top) top = focus;
  if (focus >= top + RE_WINDOW) top = focus - RE_WINDOW + 1;
  if (top < 0) top = 0;
}

static void goTo(int page2) {
  page = page2;
  focus = 0; top = 0;
  confirmingRemove = -1;
  memset(focusAnim, 0, sizeof focusAnim);
}

// --- EVENTOS -----------------------------------------------------------------

static void apply(void) {
  int n = nLines();
  if (n < 1) return;
  if (page == RE_PAGE_CONTACTS) {
    if (focus >= nCtts) {
      backToContacts = 1;
      goTo(RE_PAGE_FRIENDS);
      return;
    }
    snprintf(targetId,   sizeof targetId,   "%s", ctts[focus].id);
    snprintf(targetName, sizeof targetName, "%s", ctts[focus].name_str);
    goTo(RE_PAGE_MODELS);
    return;
  }
  if (page == RE_PAGE_MODELS) {
    // THE TEMPLATE INDEX IS WHAT TRAVELS, not the phrase: that way the same
    // recommendation arrives in Portuguese on one TV and in English on the other.
    if (recommend_send(&item, targetId, focus, "")) {
      snprintf(notice, sizeof notice, i18n("Sending to %s..."), targetName);
    } else {
      snprintf(notice, sizeof notice, "%s",
               i18n("Could not send. Try again."));
      closeEm = SDL_GetTicks() + 2200;
    }
    goTo(RE_PAGE_CONTACTS);
    return;
  }
  // Amigos.
  if (focus == 0) {
    recommend_search_trakt();
    return;
  }
  if (focus == 1) {
    keyboard_open("Your friend's code",
                  "Six letters or numbers, just as they gave them to you.", 6);
    return;
  }
  { int c = focus - 2;
    if (c < 0 || c >= nCtts) return;
    if (confirmingRemove != c) { confirmingRemove = c; return; }
    recommend_remove_contact(ctts[c].id);
    confirmingRemove = -1;
    reloadContacts();
    adjustWindow(); }
}

void rec_send_event(const SDL_Event *e) {
  SDL_Keycode k;
  if (!is_open) return;
  if (keyboard_is_open()) { keyboard_event(e); return; }
  if (e->type != SDL_KEYDOWN) return;
  k = e->key.keysym.sym;
  // Auto-repeat is NEVER a second choice: whoever wants to click twice releases
  // and presses again. Without this, the still-held OK that came from the
  // context menu would pick the first friend in the list on its own.
  if (e->key.repeat && keyOk(k)) return;
  if (k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE ||
      k == SDLK_DELETE || k == SDLK_LEFT ||
      e->key.keysym.scancode == NV_SCANCODE_BACK) {
    // GOES BACK ONE STEP, and doesn't close the modal: whoever got the friend
    // wrong wants to change friends, not start over from the poster.
    if (confirmingRemove >= 0) { confirmingRemove = -1; return; }
    if (page == RE_PAGE_MODELS)  { goTo(RE_PAGE_CONTACTS); return; }
    if (page == RE_PAGE_FRIENDS && backToContacts) {
      backToContacts = 0;
      goTo(RE_PAGE_CONTACTS);
      return;
    }
    is_open = 0;
    return;
  }
  if (k == SDLK_UP)   { focus--; confirmingRemove = -1; adjustWindow(); return; }
  if (k == SDLK_DOWN) { focus++; confirmingRemove = -1; adjustWindow(); return; }
  if (keyOk(k)) { apply(); return; }
}

void rec_send_update(float dt, Uint32 now) {
  int est;
  if (!is_open && anim < 0.002f) { anim = 0.0f; return; }
  anim = settings_animations_reduced()
           ? (is_open ? 1.0f : 0.0f)
           : anim_spring(anim, is_open ? 1.0f : 0.0f, dt, NV_SPRING_SCREEN);
  keyboard_update(dt, now);
  { int i;
    for (i = 0; i < RE_MAXL; i++)
      focusAnim[i] = settings_animations_reduced()
        ? (is_open && focus == i ? 1.0f : 0.0f)
        : anim_spring(focusAnim[i], is_open && focus == i ? 1.0f : 0.0f,
                    dt, NV_SPRING_FOCUS); }
  if (!is_open) return;

  // THE LIST IS REREAD PER FRAME, and not only on opening. The recommend.c
  // thread probes every 60 s and a friend can join with this screen open — and,
  // more commonly, joins because of the "search on Trakt" or the code that was
  // just typed. It costs a mutex and a memcpy of up to 40 records, only while
  // the modal is up.
  reloadContacts();

  // THE TYPED CODE BECOMES A REQUEST ONLY WHEN THE KEYBOARD CLOSES, and not on
  // every key: keyboard_result() is consumed on read, so this block runs once
  // per confirmation.
  { int r = keyboard_result();
    if (r == KEYBOARD_READY && !recommend_link(keyboard_text()))
      snprintf(notice, sizeof notice, "%s",
               i18n("The code has 6 letters or numbers.")); }

  // THE RESULT COMES FROM recommend.c's THREAD, not from here: this screen only
  // reads the state and turns it into the short phrase in the footer.
  est = recommend_link_state();
  if (est == REC_VINC_GOING) {
    snprintf(notice, sizeof notice, "%s", i18n("Looking up that code..."));
  } else if (est == REC_VINC_OK) {
    const char *name_str = recommend_link_name();
    snprintf(notice, sizeof notice, i18n("%s is now your friend"),
             name_str[0] ? name_str : i18n("Your friend"));
    recommend_link_clear();
    reloadContacts();
  } else if (est == REC_VINC_NOT_FOUND) {
    snprintf(notice, sizeof notice, "%s",
             i18n("Nobody has that code. Check the 6 characters."));
    recommend_link_clear();
  } else if (est == REC_VINC_ME_SAME) {
    snprintf(notice, sizeof notice, "%s", i18n("That code is your own."));
    recommend_link_clear();
  } else if (est == REC_VINC_CRASH) {
    snprintf(notice, sizeof notice, "%s",
             i18n("Could not add them. Try again."));
    recommend_link_clear();
  }

  est = recommend_trakt_state();
  if (est == REC_TRAKT_GOING) {
    snprintf(notice, sizeof notice, "%s", i18n("Searching on Trakt..."));
  } else if (est == REC_TRAKT_READY) {
    int n = recommend_trakt_found();
    if (n > 0) snprintf(notice, sizeof notice,
                        i18n("%d Trakt friend(s) joined your list"), n);
    // THE HONEST PHRASE, and not "nothing found": the reason for zero is not a
    // search failure, it is that nobody he follows has installed the app yet —
    // and that is what he needs to know to go chase the code.
    else snprintf(notice, sizeof notice, "%s",
                  i18n("Nobody you follow on Trakt uses Nuvio yet."));
    recommend_trakt_clear();
    reloadContacts();
  } else if (est == REC_TRAKT_NO_ACCOUNT) {
    snprintf(notice, sizeof notice, "%s",
             i18n("No Trakt account on this device."));
    recommend_trakt_clear();
  }

  est = recommend_send_state();
  if (targetName[0] && !closeEm) {
    if (est == REC_SEND_OK) {
      snprintf(notice, sizeof notice, i18n("Sent to %s"), targetName);
      closeEm = now + 1400;
      recommend_send_clear();
    } else if (est == REC_SEND_CRASH) {
      snprintf(notice, sizeof notice, "%s",
               i18n("Could not send. Try again."));
      closeEm = now + 2400;
      recommend_send_clear();
    }
  }
  if (closeEm && (Sint32)(now - closeEm) >= 0) { is_open = 0; closeEm = 0; }
  adjustWindow();
}

// --- DESENHO -----------------------------------------------------------------

// Normalized logo from the catalog. An SVG without a rasterizer is treated as
// absent; in that case the typographic title takes the art's place, without
// reserving a hole.
static const char *urlLogoTitle(void) {
  static char url[512];
  const char *u;
  size_t n;
  if (!hasItem || !item.logo[0] || page == RE_PAGE_FRIENDS) return NULL;
  u = hero_art_url_logo_larg(item.logo, RE_LOGO_W);
  if (!u || !u[0]) return NULL;
  n = strlen(u);
  if (n >= sizeof url) return NULL;
  memcpy(url, u, n + 1);
  return url;
}

static void drawLogo(const char *url, GLuint tex, float x, float y,
                        const char *fallback, float a) {
  float asp = tex ? tex_aspect(url) : 0.0f;
  if (!tex || asp <= 0.01f) {
    TxtLine t = txt_line_cut(TXT_HEADLINE, fallback, 245, 248, 255, 255,
                                 RE_LOGO_W);
    txt_draw_alpha(t, x, y + (RE_LOGO_H - t.h) * 0.5f, a);
    return;
  }
  { float w = RE_LOGO_W, h = w / asp;
    GfxRect r;
    GfxMode mode;
    if (h > RE_LOGO_H) { h = RE_LOGO_H; w = h * asp; }
    r = (GfxRect){ x + (RE_LOGO_W - w) * 0.5f,
                   y + (RE_LOGO_H - h) * 0.5f, w, h };
    mode = tex_brand_dark(url) ? GFX_BRAND : GFX_TEXT;
    gfx_rect(r, tex, mode, 0, 0, 0, 0, 0.96f, 0.97f, 0.99f, a);
  }
}

// The six code boxes. Centered in `larg` starting from `x`.
static float drawCode(float x, float y, float larg, float a) {
  const char *cod = recommend_my_code();
  int i, n = 6;
  float bw = RE_COD_W;
  // LEFT-ALIGNED, like everything else on the card. Centered within the usable
  // width, the block of six boxes was born ~60px to the right of the paragraph
  // that explains it, and in the capture the two fought over one margin.
  if (bw * (float)n + RE_COD_GAP * (float)(n - 1) > larg)
    bw = (larg - RE_COD_GAP * (float)(n - 1)) / (float)n;
  for (i = 0; i < n; i++) {
    GfxRect b = { x, y, bw, RE_COD_H };
    char ch[2];
    // gfx_color's RADIUS IS A FRACTION OF THE HEIGHT, not pixels. A "14" here would
    // become a 116px-tall pill — and that is how the first version of this
    // feature came out in the photo.
    gfx_color(b, 14.0f / RE_COD_H, 1.0f, 1.0f, 1.0f, 0.10f * a);
    if ((int)strlen(cod) == n) {
      TxtLine t;
      ch[0] = cod[i]; ch[1] = 0;
      t = txt_line(TXT_TITLE2, ch, 246, 248, 255, 255);
      txt_draw_alpha(t, b.x + (b.w - t.w) * 0.5f,
                         b.y + (b.h - t.h) * 0.5f, a);
    }
    x += bw + RE_COD_GAP;
  }
  return RE_COD_H;
}

// The contact of row `i` of this page, or NULL when the row is an action.
static const RecContact *contactDaLine(int i) {
  if (page == RE_PAGE_CONTACTS) return (i >= 0 && i < nCtts) ? &ctts[i] : NULL;
  if (page == RE_PAGE_FRIENDS)   return (i >= 2 && i - 2 < nCtts) ? &ctts[i - 2] : NULL;
  return NULL;
}

// "Seus amigos" (Your friends) header between the two actions and the list, on
// the friends screen (owner, 20/09/2026: "separar com o titulo que sao amigos
// ja adicionados" — separate with the title that they are already-added friends).
#define RE_SECTION 44.0f
static float sectionBefore(int i) {
  return (page == RE_PAGE_FRIENDS && i == 2 && nCtts > 0) ? RE_SECTION : 0.0f;
}

// THE ROW: the primary button's surface (button_surface — rest tinted gray,
// focus in the highlight color with diffuse light behind, pill radius and no
// ring) and the label in the ink it returns. It is only not button_pill
// because the friend's row carries their PHOTO, fitted into the pill with 8 px
// of slack.
static void drawLine(float x, float y, const char *rot, float f,
                         float a, const RecContact *c) {
  GfxRect r = { x, y, RE_INNER, RE_LINE };
  float tx = r.x + BUTTON_PAD_X;
  int color = button_surface(r, f, a);
  // FRIEND'S PHOTO (or the initial), as in the Social tab: the row with only the
  // name didn't say who it was.
  if (c) {
    float d = RE_LINE - 16.0f;
    GfxRect av = { r.x + 8.0f, y + 8.0f, d, d };
    rec_avatar(av, c->avatar, c->name_str, c->id, a);
    tx = av.x + d + 18.0f;
  }
  { TxtLine t = txt_line_cut(TXT_DET_BUTTON, rot, color, color, color, 255,
                                 r.x + r.w - BUTTON_PAD_X - tx);
    txt_draw_alpha(t, tx, y + (RE_LINE - t.h) * 0.5f, a); }
}

void rec_send_draw(Uint32 now) {
  float a = anim_smooth(anim), alt, x, y, cab, cabTop, hx, hy, hw;
  int i, n, vis;
  GLuint logoTex;
  const char *title_text, *hat, *question, *footer, *logo;
  (void)now;
  if (anim < 0.01f) return;

  n = nLines();
  vis = n < RE_WINDOW ? n : RE_WINDOW;
  if (vis < 1) vis = 1;
  logo = urlLogoTitle();
  logoTex = logo ? tex_get_larg(logo, RE_LOGO_W) : 0;

  // HEADER HEIGHT, per page. The friends one carries the six code boxes and two
  // lines of explanation; the other two carry only the title and the question.
  // A single height would leave a 200px hole in the other two.
  //
  // The logo follows both steps of the send flow, keeping the same frame.
  //
  // 170 WITHOUT LOGO, and not 120: hat + title + meta already reach ~118, and
  // with 120 the question ("Para quem?", To whom?) fell BELOW the first line. In
  // the message step with a logo the friend's name comes before the art, and
  // the stack is ~30 px taller than in the contacts step.
  cabTop = !logo ? 170.0f
          : page == RE_PAGE_MODELS ? RE_LOGO_CAB + 30.0f : RE_LOGO_CAB;
  if (page == RE_PAGE_FRIENDS)          cab = 162.0f + RE_COD_H + 112.0f;
  else if (page == RE_PAGE_CONTACTS && nCtts == 0) cab = cabTop + 116.0f;
  else                                  cab = cabTop;

  alt = RE_PAD * 2.0f + cab + (float)vis * (RE_LINE + RE_GAP) - RE_GAP
        + RE_FOOTER;
  { int k; for (k = top; k < n && k - top < RE_WINDOW; k++) alt += sectionBefore(k); }
  x = (NV_SCREEN_W - RE_W) * 0.5f;
  y = (NV_SCREEN_H - alt) * 0.5f;
  y += (1.0f - a) * 40.0f;

  gfx_color((GfxRect){ 0, 0, NV_SCREEN_W, NV_SCREEN_H }, 0.0f, 0, 0, 0, 0.72f * anim);
  // THE POSTER MENU'S FLOATING CARD (ctxmenu.c): same background, 28 px corners
  // by the shorter side and the highlight light coming in from the top corner.
  { GfxRect p = { x, y, RE_W, alt };
    float ar, ag, ab, smaller = alt < RE_W ? alt : RE_W, radius = 28.0f / smaller;
    settings_accent(&ar, &ag, &ab);
    gfx_color(p, radius, 0.055f, 0.058f, 0.068f, 0.94f * a);
    gfx_light_corner(p, radius, RE_W * 0.1f, -RE_W * 0.1f, RE_W * 0.65f,
                  ar, ag, ab, 0.22f * a); }

  if (page == RE_PAGE_FRIENDS) {
    hat = "FRIENDS";
    title_text = hasItem || backToContacts ? "Add a friend" : "Your friends";
    question = "Your code";
  } else if (page == RE_PAGE_CONTACTS) {
    hat = "RECOMMEND TO A FRIEND";
    title_text = item.title_text;
    question = "To whom?";
  } else {
    hat = "RECOMMEND TO A FRIEND";
    title_text = targetName;
    question = "What to say?";
  }

  // THE LOGO takes the title's place, not a poster column. On the message screen
  // it comes after the recipient's name to keep the hierarchy.
  hx = x + RE_PAD; hw = RE_INNER;
  hy = y + RE_PAD;
  if (!logo) {
    // THE HAT ONLY SURVIVES WHERE THERE IS NO LOGO, and the reason is that it is
    // the REPEATED HALF of the header. "RECOMENDAR A UM AMIGO" (RECOMMEND TO A
    // FRIEND) and "Para quem?" (To whom?) say the same thing — to a friend, to
    // whom — and two lines saying the same thing around the title are what make
    // a card look like a form.
    //
    // OF THE TWO, THE QUESTION IS THE ONE THAT STAYS: it CHANGES between the two
    // steps ("Para quem?" and "O que dizer?", What to say?), so it is the one that
    // says where the person is in the gesture; the hat is the same in both and
    // was already said by the menu item that opened this, one tap back. On the
    // FRIENDS screen it stays, because there is no logo there and "AMIGOS" is
    // the only line that names the screen.
    TxtLine t = txt_line(TXT_CAPTION2, hat, 174, 178, 188, 255);
    txt_draw_alpha(t, hx, hy, a * 0.95f);
    hy += 28.0f;
  }

  if (logo && page == RE_PAGE_CONTACTS) {
    drawLogo(logo, logoTex, hx, hy, item.title_text, a);
    hy += RE_LOGO_H + 8.0f;
    if (item.meta[0]) {
      TxtLine t = txt_line_cut(TXT_DET_META2, item.meta, 190, 192, 200,
                                   255, hw);
      txt_draw_alpha(t, hx, hy, a * 0.95f);
      hy += t.h + 8.0f;
    }
  } else {
    // In the friend step their name still comes first; the movie's brand takes
    // the next line. Without a logo, the written title is the fallback.
    hy += txt_block(TXT_HEADLINE, title_text, 245, 248, 255, hx, hy, hw, 46.0f,
                    a, 2) + 6.0f;
    if (logo) {
      drawLogo(logo, logoTex, hx, hy, item.title_text, a);
      hy += RE_LOGO_H + 6.0f;
    }
    // On the FRIENDS screen there is no subtitle: the work's name there answers
    // nothing ("Adicionar um amigo", Add a friend) and pushed "Seu codigo" (Your
    // code) up over the code boxes.
    { const char *sub = page == RE_PAGE_FRIENDS ? ""
                         : page == RE_PAGE_CONTACTS ? item.meta
                         : logo ? item.meta : item.title_text;
      if (sub[0]) {
        TxtLine t = txt_line_cut(TXT_DET_META2, sub, 190, 192, 200, 255,
                                     hw);
        txt_draw_alpha(t, hx, hy, a * 0.95f);
        hy += t.h + 8.0f;
      } }
    // THE QUESTION GOES DOWN NEXT TO THE LIST, and doesn't follow the title's
    // flow. It is the LIST'S LABEL, not the third line of the work's
    // identification: with it stuck to "1994 · 2h22" the two became a gray
    // two-line paragraph and the question lost what it labels. Anchored 50px
    // from the end of the header it sits ~22px from the first row, that is,
    // closer to what it asks about than to what it doesn't ask about.
    //
    // It is a FLOOR, not a position: with a two-line title plus the meta the
    // flow already reaches 182 and takes over. Without the max the text would
    // overlap.
    //
    // IN THE EMPTY STATE IT DOESN'T GO DOWN. There, what occupies the end of the
    // header is the "Nenhum amigo ainda" (No friends yet) block, and the question
    // pushed down touched it at 8px — the two became a single paragraph in the
    // capture. Without the anchor the question stays next to the title and 55px
    // are left up to the block, which is the same breathing room as the other
    // screens.
    //
    // ON THE FRIENDS SCREEN EITHER: there the question ("Seu codigo", Your code)
    // labels the code boxes, which start at 120 px — the anchor put it on top of
    // them.
    if (!(page == RE_PAGE_CONTACTS && nCtts == 0) && page != RE_PAGE_FRIENDS) {
      float anchor = y + RE_PAD + cabTop - 50.0f;
      if (hy < anchor) hy = anchor;
    }
  }
  { TxtLine t = txt_line(TXT_DET_META2, question, 150, 154, 163, 255);
    txt_draw_alpha(t, hx, hy, a * 0.9f); }

  if (page == RE_PAGE_FRIENDS) {
    float cy = y + RE_PAD + 120.0f;
    cy += drawCode(x + RE_PAD, cy, RE_INNER, a) + 16.0f;
    // AS A BLOCK for the same reason as the empty state: in English the phrase is
    // longer than in Portuguese, and a cut line loses its end.
    cy += txt_block(TXT_CAPTION,
        recommend_my_code()[0]
          ? "Read this code out to your friend. They type it here and you both become contacts."
          // NO CODE YET IS NOT AN ERROR: /v1/eu hasn't answered yet, and that is
          // normal in the first seconds of startup or with the TV offline.
          : "Your code shows up as soon as the TV reaches the service.",
        200, 204, 214, x + RE_PAD, cy, RE_INNER, 30.0f, a * 0.95f, 2) + 6.0f;
    // THE TRAKT LINE FOLLOWS THE BLOCK, and not a fixed offset: in English the
    // phrase above goes to two lines and the two would overlap.
    { TxtLine t = txt_line_cut(TXT_CAPTION2,
          "Trakt friends join on their own once they install the app.",
          160, 164, 175, 255, RE_INNER);
      txt_draw_alpha(t, x + RE_PAD, cy, a * 0.88f); }
  } else if (page == RE_PAGE_CONTACTS && nCtts == 0) {
    // THE EMPTY STATE SAYS WHY, and not just "empty". The list is empty because
    // the Trakt link only reaches those who ALREADY use the service — and the old
    // phrase ("Amigos do Trakt entram sozinhos", Trakt friends join by themselves)
    // said the half that makes it look like the application is broken, since
    // they didn't join.
    // AS A BLOCK, and not on one cut line: the phrase has two clauses and the
    // first version came out in the capture ending in "Para os..." — that is, the
    // half that says WHAT TO DO was precisely the one that didn't fit.
    // BELOW THE HEADER AND AT FULL WIDTH, and not in a column: they are two
    // clauses that already used the whole 764px, and squeezed into 634 beside
    // the
    // squeezed into a column they would become three lines — one more than is
    // accepted, that is, the end of the phrase (what to DO) would vanish again.
    // The offsets follow `cabTop` instead of the hardcoded 120 of before,
    // otherwise the block would cross the header.
    TxtLine t1 = txt_line(TXT_CALLOUT, "No friends yet",
                            240, 242, 248, 255);
    txt_draw_alpha(t1, x + RE_PAD, y + RE_PAD + cabTop - 14.0f, a * 0.96f);
    txt_block(TXT_CAPTION,
        "Trakt friends join on their own, but only after they install the app. For everyone else, swap the 6-character code.",
        190, 194, 204, x + RE_PAD, y + RE_PAD + cabTop + 26.0f, RE_INNER,
        30.0f, a * 0.9f, 2);
  }

  { float extra = 0.0f;
    for (i = top; i < n && i - top < RE_WINDOW; i++) {
      float by;
      if (sectionBefore(i) > 0.0f) {
        TxtLine t = txt_line(TXT_CAPTION2, "Your friends", 150, 154, 165, 255);
        extra += sectionBefore(i);
        by = y + RE_PAD + cab + (float)(i - top) * (RE_LINE + RE_GAP) + extra;
        txt_draw_alpha(t, x + RE_PAD, by - t.h - 10.0f, a * 0.9f);
      } else
        by = y + RE_PAD + cab + (float)(i - top) * (RE_LINE + RE_GAP) + extra;
      drawLine(x + RE_PAD, by, label2(i), i < RE_MAXL ? focusAnim[i] : 0.0f,
                   a, contactDaLine(i));
    } }

  if (notice[0]) {
    TxtLine t = txt_line_cut(TXT_CAPTION, notice, 214, 218, 228, 255,
                                 RE_INNER);
    txt_draw_alpha(t, x + RE_PAD, y + alt - RE_PAD - RE_FOOTER + 4.0f,
                       a * 0.95f);
  }
  // Only the step that is not obvious: Back goes one page back in here.
  footer = page == RE_PAGE_CONTACTS && !hasItem ? NULL : "Back for the previous step";
  if (footer) { TxtLine t = txt_line(TXT_CAPTION2, footer, 155, 159, 169, 255);
    txt_draw_alpha(t, x + RE_PAD, y + alt - RE_PAD - t.h, a * 0.86f); }

  // The keyboard sits ON TOP of this modal, and not in its place: it is a short
  // question about the screen that remains valid behind it.
  keyboard_draw(now);
}
