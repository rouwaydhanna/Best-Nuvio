// See field.h: one plain text field filled by the TV's own keyboard.
#include "field.h"
#include "gfx.h"
#include "text.h"
#include "anim.h"
#include "layout.h"
#include "settings.h"
#include "lang.h"
#include <stdio.h>
#include <string.h>

#define CP_W     1100.0f
#define CP_H      420.0f
#define CP_PAD     48.0f
#define CP_FIELD_H 84.0f
#define CP_BTN_W  220.0f
#define CP_BTN_H   64.0f

static int   is_open, result, focus;          // foco: 0 field, 1 Save, 2 Cancel
static int   secret;
static float anim;
static char  text[FIELD_MAX + 1], title_text[96], hint[200];
// Text being composed by the keyboard (SDL_TEXTEDITING) and not committed yet.
// Some TV keyboards only ever send this; it counts as typed when saving.
static char  composite[FIELD_MAX + 1];
static int   maxN;
static int   kindWatched[4];
// A desktop keyboard sends KEYDOWN 'a' and then TEXTINPUT "a" for one press;
// the key path types it and the matching text right after is skipped.
static char  lastKey;
static Uint32 lastKeyEm;   // which input paths the keyboard used, for the log

static int onPage, selected;     // see field_open_on_page
static SDL_Rect area;
static Uint32 openedAt, startedAt;
// OK as the app sees it: down, when it last went down, and whether that press was
// a new one (a held key repeats every few ms, whatever SDL says of it).
static int    okDown, okFresh, waitsUp;
static Uint32 okLast;
#define CP_OK_WAIT_MS 1000u      // the release never came: do not wait forever
static int isOk(SDL_Keycode k) { return k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_RETURN2; }

static void keyboard(int enable) {
  if (enable) {
    SDL_SetTextInputRect(&area);
    SDL_StartTextInput();
    waitsUp = 0; startedAt = SDL_GetTicks();
  } else if (SDL_IsTextInputActive()) {
    SDL_StopTextInput();
  }
}

static void opens(int max) {
  is_open = 1; result = FIELD_NOTHING; focus = 0;
  text[0] = composite[0] = 0; lastKey = 0;
  memset(kindWatched, 0, sizeof kindWatched);
  maxN = max > 0 && max <= FIELD_MAX ? max : FIELD_MAX;
  openedAt = SDL_GetTicks();
  waitsUp = okDown;
  if (!waitsUp) keyboard(1);
  printf("[field] opened%s (max %d), TV keyboard %s\n", onPage ? " on the page" : "", maxN,
         waitsUp ? "comes when OK is released" : "requested");
  fflush(stdout);
}
void field_saw(const SDL_Event *e) {
  if ((e->type != SDL_KEYDOWN && e->type != SDL_KEYUP) || !isOk(e->key.keysym.sym)) return;
  if (e->type == SDL_KEYDOWN) {
    Uint32 now = SDL_GetTicks();
    okFresh = !e->key.repeat || now - okLast > 400u;
    okDown = 1; okLast = now;
    return;
  }
  okDown = 0;
  if (is_open && waitsUp) keyboard(1);
}
void field_open(const char *t, const char *d, int max, int hide) {
  onPage = selected = 0; secret = hide;
  snprintf(title_text, sizeof title_text, "%s", t ? t : "");
  snprintf(hint, sizeof hint, "%s", d ? d : "");
  area = (SDL_Rect){ (int)((NV_SCREEN_W - CP_W) * 0.5f + CP_PAD),
                     (int)((NV_SCREEN_H - CP_H) * 0.5f + 150.0f),
                     (int)(CP_W - CP_PAD * 2.0f), (int)CP_FIELD_H };
  opens(max);
}
void field_open_on_page(SDL_Rect where, const char *initial, int max) {
  onPage = 1; secret = 0;
  area = where;
  opens(max);
  snprintf(text, (size_t)maxN + 1, "%s", initial ? initial : "");
  selected = text[0] != 0;
}

int field_is_open(void) { return is_open; }
int field_result(void) { int r = result; result = FIELD_NOTHING; return r; }
const char *field_text(void) { return text; }
int field_selected(void) { return is_open && selected; }
const char *field_live(void) {
  static char v[FIELD_MAX * 2 + 2];
  snprintf(v, sizeof v, "%s%s", text, composite);
  return v;
}

static void attach(const char *s) {
  size_t n;
  if (selected && s && *s) { selected = 0; text[0] = 0; }
  n = strlen(text);
  while (s && *s) {
    // Whole UTF-8 characters: a long text must not end in half a letter.
    size_t k = 1;
    while (((unsigned char)s[k] & 0xC0) == 0x80) k++;
    if (n + k > (size_t)maxN) break;
    if ((unsigned char)*s >= 32 && *s != 127) { memcpy(text + n, s, k); n += k; }
    s += k;
  }
  text[n] = 0;
}
static void eraseLast(char *s) {   // a whole UTF-8 character, not one byte of it
  size_t n = strlen(s);
  while (n > 0 && ((unsigned char)s[n - 1] & 0xC0) == 0x80) n--;
  if (n > 0) n--;
  s[n] = 0;
}
static void eraseOne(void) {
  if (selected) { selected = 0; text[0] = 0; }
  else eraseLast(composite[0] ? composite : text);
}
static void close_(int r) {
  if ((r == FIELD_READY || onPage) && composite[0]) attach(composite);
  composite[0] = 0;
  is_open = selected = waitsUp = 0; result = r;
  keyboard(0);
  printf("[field] closed: %s, %d characters (textinput=%d editing=%d keys=%d)\n",
         r == FIELD_READY ? "save" : "cancel", (int)strlen(text),
         kindWatched[1], kindWatched[2], kindWatched[3]);
  fflush(stdout);
}
void field_dismiss(void) {
  if (!is_open) return;
  close_(FIELD_CANCELLED);
  result = FIELD_NOTHING;
}
static void watched(int i) {
  if (!kindWatched[i]) {
    printf("[field] keyboard delivers via %s\n",
           i == 1 ? "SDL_TEXTINPUT" : i == 2 ? "SDL_TEXTEDITING" : "SDL_KEYDOWN");
    fflush(stdout);
  }
  kindWatched[i]++;
}

void field_event(const SDL_Event *e) {
  SDL_Keycode k;
  if (!is_open) return;
  // THREE WAYS IN, because which one the LG keyboard uses is not documented:
  // committed text, text still being composed, and plain key events.
  if (e->type == SDL_TEXTINPUT) {
    watched(1);
    if (e->text.text[0] == '\n' || e->text.text[0] == '\r') {   // Enter, sent as text
      printf("[field] Enter came as text\n");
      close_(FIELD_READY);
      return;
    }
    composite[0] = 0;
    if (lastKey && e->text.text[0] == lastKey && !e->text.text[1] &&
        SDL_GetTicks() - lastKeyEm < 250) { lastKey = 0; return; }
    lastKey = 0;
    attach(e->text.text);
    return;
  }
  if (e->type == SDL_TEXTEDITING) {
    watched(2);
    snprintf(composite, sizeof composite, "%s", e->edit.text);
    if (selected && composite[0]) { selected = 0; text[0] = 0; }
    return;
  }
  if (e->type != SDL_KEYDOWN) return;
  k = e->key.keysym.sym;
  // On a page there is nothing to save or cancel. An arrow that gets here means
  // that the TV's keyboard is gone, because it keeps them to itself while it is up.
  if (onPage && (k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_UP || k == SDLK_DOWN ||
                 k == SDLK_LEFT || k == SDLK_RIGHT)) {
    printf("[field] left with %s\n", SDL_GetKeyName(k));
    close_(FIELD_CANCELLED);
    return;
  }
  // Back on the remote reaches here as AC_BACK (main.c normalises webOS's 482),
  // so Backspace is the keyboard's delete key, never "leave".
  // Back with the TV keyboard up and something typed only puts the keyboard
  // away (the keyboard's own Back may reach us too); Back again cancels.
  if (k == SDLK_AC_BACK || k == SDLK_ESCAPE) {
    if (SDL_IsTextInputActive() && (text[0] || composite[0])) { keyboard(0); return; }
    close_(FIELD_CANCELLED);
    return;
  }
  if (k == SDLK_BACKSPACE || k == SDLK_DELETE) {
    eraseOne();
    return;
  }
  if (k == SDLK_v && (e->key.keysym.mod & (KMOD_CTRL | KMOD_GUI))) {
    char *clip = SDL_HasClipboardText() ? SDL_GetClipboardText() : NULL;
    attach(clip); SDL_free(clip);
    return;
  }
  if (isOk(k)) {
    // The OK that opened the keyboard is not its Enter, however long it is held.
    // `repeat` alone does not tell: see field_saw in field.h.
    int skip = waitsUp || !okFresh || (onPage && SDL_GetTicks() - startedAt < 450u);
    printf("[field] Enter: %s (repeat=%d, %u ms after the keyboard, composing %d)\n",
           skip ? "ignored" : "taken", e->key.repeat, (unsigned)(SDL_GetTicks() - startedAt),
           (int)strlen(composite));
    fflush(stdout);
    if (skip) return;
    // The keyboard's Enter (or OK on Save) saves; OK on the field brings the
    // TV keyboard back if it was dismissed; OK on Cancel cancels.
    if (focus == 2) close_(FIELD_CANCELLED);
    else if (focus == 1 || SDL_IsTextInputActive()) close_(FIELD_READY);
    else keyboard(1);
    return;
  }
  if (k == SDLK_DOWN) { if (focus == 0) { focus = 1; keyboard(0); } return; }
  if (k == SDLK_UP)   { if (focus > 0) { focus = 0; keyboard(1); } return; }
  if (k == SDLK_LEFT)  { if (focus == 2) focus = 1; return; }
  if (k == SDLK_RIGHT) { if (focus == 1) focus = 2; return; }
  // A keyboard that sends key presses instead of text: printable keys type.
  if (!(e->key.keysym.mod & (KMOD_CTRL | KMOD_GUI | KMOD_ALT)) && k >= 32 && k < 127) {
    char c[2] = { (char)k, 0 };
    if ((e->key.keysym.mod & KMOD_SHIFT) && k >= 'a' && k <= 'z') c[0] = (char)(k - 32);
    if (e->key.keysym.mod & KMOD_SHIFT) {
      const char *of = "-=;',./`[]\\1234567890", *to = "_+:\"<>?~{}|!@#$%^&*()";
      const char *p = strchr(of, c[0]);
      if (p) c[0] = to[p - of];
    }
    watched(3);
    attach(c);
    lastKey = c[0]; lastKeyEm = SDL_GetTicks();
  }
}

void field_update(float dt) {
  if (is_open && waitsUp && SDL_GetTicks() - openedAt > CP_OK_WAIT_MS) { okDown = 0; keyboard(1); }
  if ((!is_open || onPage) && anim < 0.002f) { anim = 0.0f; return; }
  { float t = is_open && !onPage ? 1.0f : 0.0f;
    anim = settings_animations_reduced() ? t : anim_spring(anim, t, dt, NV_SPRING_SCREEN); }
}

static void button(float x, float y, const char *rot, int sel, float a) {
  int tone = sel ? 20 : 236;
  gfx_color((GfxRect){ x, y, CP_BTN_W, CP_BTN_H }, 0.5f, 1, 1, 1, (sel ? 1.0f : 0.10f) * a);
  { TxtLine l = txt_line(TXT_BODY, i18n(rot), tone, tone, tone, 255);
    txt_draw_alpha(l, x + (CP_BTN_W - l.w) * 0.5f, y + (CP_BTN_H - l.h) * 0.5f, a); }
}

void field_draw(Uint32 now) {
  float a = anim_smooth(anim), x, y, cx;
  char shows[FIELD_MAX * 3 + 8];
  if (anim < 0.01f) return;
  x = (NV_SCREEN_W - CP_W) * 0.5f;
  y = (NV_SCREEN_H - CP_H) * 0.5f + (1.0f - a) * 30.0f;
  gfx_color((GfxRect){ 0, 0, NV_SCREEN_W, NV_SCREEN_H }, 0, 0, 0, 0, 0.72f * anim);
  gfx_color((GfxRect){ x, y, CP_W, CP_H }, 28.0f / CP_H, 0.075f, 0.078f, 0.088f, 0.99f * a);
  { TxtLine l = txt_line(TXT_HEADLINE, i18n(title_text), 245, 248, 255, 255);
    txt_draw_alpha(l, x + CP_PAD, y + CP_PAD, a); }
  if (hint[0])
    txt_block(TXT_CAPTION2, i18n(hint), 160, 164, 175, x + CP_PAD, y + CP_PAD + 52.0f,
              CP_W - CP_PAD * 2.0f, 28.0f, a * 0.9f, 2);
  // The field. A secret shows its start and end only, enough to check it.
  { GfxRect f = { x + CP_PAD, y + 150.0f, CP_W - CP_PAD * 2.0f, CP_FIELD_H };
    size_t n;
    gfx_color(f, 14.0f / f.h, 1, 1, 1, (focus == 0 ? 0.14f : 0.06f) * a);
    if (focus == 0) gfx_ring_outside(f, 14.0f / f.h, 2.0f, 2.0f, 0.95f, 0.96f, 0.99f, 0.8f * a);
    snprintf(shows, sizeof shows, "%s%s", text, composite);
    n = strlen(shows);
    if (secret && n > 20)
      snprintf(shows + 10, sizeof shows - 10, "\xE2\x80\xA6%s", text + strlen(text) - 8);
    cx = f.x + 24.0f;
    if (shows[0]) {
      TxtLine l = txt_line_cut(TXT_CALLOUT, shows, 246, 248, 255, 255, f.w - 48.0f);
      txt_draw_alpha(l, cx, f.y + (f.h - l.h) * 0.5f, a);
      cx += l.w;
    } else {
      TxtLine l = txt_line(TXT_CALLOUT, i18n("Type with the TV keyboard"), 120, 124, 134, 255);
      txt_draw_alpha(l, cx, f.y + (f.h - l.h) * 0.5f, a);
    }
    if (focus == 0 && ((now / 500) % 2 == 0 || settings_animations_reduced()))
      gfx_color((GfxRect){ cx + 3.0f, f.y + 22.0f, 3.0f, f.h - 44.0f }, 0.5f, 0.95f, 0.96f, 0.99f, a);
    { char cont[48];
      snprintf(cont, sizeof cont, "%d / %d", (int)strlen(text) + (int)strlen(composite), maxN);
      TxtLine l = txt_line(TXT_CAPTION2, cont, 140, 144, 155, 255);
      txt_draw_alpha(l, f.x + f.w - l.w, f.y + f.h + 10.0f, a); } }
  button(x + CP_PAD, y + CP_H - CP_PAD - CP_BTN_H, "Save", focus == 1, a);
  button(x + CP_PAD + CP_BTN_W + 20.0f, y + CP_H - CP_PAD - CP_BTN_H, "Cancel", focus == 2, a);
}
