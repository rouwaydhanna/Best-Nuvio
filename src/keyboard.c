// See keyboard.h for why this modal exists and what it does NOT try to be.
#include "keyboard.h"
#include "gfx.h"
#include "text.h"
#include "anim.h"
#include "layout.h"
#include "settings.h"
#include "lang.h"
#include <stdio.h>
#include <string.h>
#include <ctype.h>

// THE SAME MEASUREMENTS AS THE SEARCH GRID (search.c): 74 key with a 12 gap, and
// the same 10% growth on focus. Not a coincidence nor a copy — it is the
// size already measured for a key you can hit with the D-pad at three meters, and
// two grids in the same app with different key sizes read as two
// apps.
#define TE_KEY     74.0f
#define TE_GAP       12.0f
#define TE_COLS       6
// A LONG ALPHABET GETS COLUMNS, NOT ROWS (#88). The Xtream user/password one
// has 73 symbols: in 6 columns it needed 13 rows, the ceiling is 7 character rows
// (8 with delete/clear/done = 1080 px of modal, the whole screen), and everything
// after index 42 — 'Q' onward, ALL the digits — was outside the grid,
// neither drawn nor reachable. The user photographed the keyboard cut off at "P".
//
// 13 is half the Latin alphabet: the grid reads a-m / n-z / A-M / N-Z /
// 0-9._- / @!#$%&*+=, each row half of something the person already knows,
// and it fits in 6 rows — the SAME height as the default keyboard (994 px). Width:
// 13 x 74 + 12 x 12 = 1106 of grid, 1194 of modal, 363 of slack on each side
// at 1920. Scrolling was discarded: with everything in view there is no "there is more below"
// for the person to guess, and each extra key of distance on the D-pad costs the
// same as on a scrolled grid.
//
// Only kicks in above 42 (7 x 6): default (36), portal (39) and MAC (17) stay
// at 6 columns, pixel for pixel the layout from before.
#define TE_COLS_LONG 13
// Column ceiling: an alphabet that would not fit even in 13 x 7 (91+) widens up to here,
// 20 x 74 + 19 x 12 = 1708 + 88 = 1796 < 1920. Above 140 symbols the rest
// is left out, as it was before — no caller comes close.
#define TE_COLS_MAX  20
// CEILING on character rows + the delete/clear/done one. The DEFAULT alphabet
// takes 6 (36 characters); the IPTV portal's needs a dot, colon
// and hyphen besides a-z0-9, and does not fit in 36. Whoever opens picks the
// alphabet, and the modal adjusts — the real rows are `nRows`.
#define TE_ROWS_MAX 8
#define TE_ROWS_PAD 7          // 6 of a-z0-9 + 1 of delete/clear/done
#define TE_STEP     (TE_KEY + TE_GAP)

#define TE_SCALE     0.10f

// Box for one typed character. 6 of them with a 12 gap fit in the 504 of the
// 6-column grid, and the per-character box is what makes the code DICTATABLE over the phone:
// separate, nobody confuses "rn" with "m" nor counts a wrong letter.
#define TE_CX        76.0f
#define TE_CY        92.0f
#define TE_CGAP      12.0f
// Floor for the per-character box width: below this the TXT_TITLE2 glyph
// does not fit and the letters overlap. Measured on the owner's screenshot with maxN=24,
// where the math gave 9.5 px per box.
#define TE_CX_MIN    44.0f
#define TE_FIELD_PAD 18.0f

#define TE_PAD       44.0f
// TITLE (46) + HINT in up to two lines (2 x 28) + BOXES (92) + gaps.
//
// IT WAS 176, OFF THE TOP OF THE HEAD, and the first screenshot showed the result: the boxes for
// what was typed were born ABOVE the hint line and the two overlapped. The
// height of a modal's header is not estimated — it is the sum of what is
// inside it.
#define TE_HINT_Y    (TE_PAD + 50.0f)
#define TE_HINT_H     56.0f
#define TE_BOX_Y   (TE_HINT_Y + TE_HINT_H + 10.0f)
// 44 OF SLACK UP TO THE GRID, and not 26: the boxes for what was typed have the
// same width as the keys, and stuck against them the first screenshot read as a
// SEVENTH ROW of the keyboard instead of "what you already typed".
#define TE_CAB       (TE_BOX_Y + fieldH() + 44.0f)
#define TE_FOOTER    64.0f
#define TE_W        (gradeW() + TE_PAD * 2.0f)

#define TE_X        ((NV_SCREEN_W - TE_W) * 0.5f)


static const char *ALPHABET = "abcdefghijklmnopqrstuvwxyz0123456789";

static int   is_open, row, column;
// Character column from which the focus went down to delete/clear/done. Without it,
// going up from "done" (column 2) on a 13-wide grid landed on 'c', ten keys from
// where the person was; with it, it returns to the same key.
static int   columnBefore;
static float anim, focusAnim[TE_ROWS_MAX][TE_COLS_MAX];
static const char *alphabetCurrent = NULL;   // NULL = o padrao
static int   nRows = TE_ROWS_PAD;
static int   nCols = TE_COLS;
// KEY MODE (keyboard_open_key): a long fixed-length code such as an API key.
// The fixed prefix is not typed, the grid is hex only, and the field shows the
// code in groups of four on four lines with dim slots for what is missing, so
// the person can check it against the phone or laptop screen group by group.
static int   modeKey;
static int   words;      // more than one word: the last row starts with a space key
static char  prefixKey[24];
static Uint32 noticeKeyUntil;
#define TE_CH_LINE  50.0f
#define TE_CH_LINES 4
static float fieldH(void) {
  return modeKey ? (float)TE_CH_LINES * TE_CH_LINE + 30.0f : TE_CY;
}

static float gradeW(void) {
  return (float)nCols * TE_KEY + (float)(nCols - 1) * TE_GAP;   // 504 with 6
}

// The modal's height depends on how many rows the alphabet asked for, so the three
// measurements that depend on it became a function. They are still the same calculation.
static float gradeH(void) {
  return (float)nRows * TE_KEY + (float)(nRows - 1) * TE_GAP;
}
static float teH(void) { return TE_CAB + gradeH() + TE_FOOTER + TE_PAD; }
static float teY(void) { return (NV_SCREEN_H - teH()) * 0.5f; }
static const char *alpha(void) { return alphabetCurrent ? alphabetCurrent : ALPHABET; }
static char  text[KEYBOARD_MAX + 1];
static int   n, maxN, result;
static char  titleCurrent[96], hintCurrent[160];

const char *keyboard_alphabet(void) { return ALPHABET; }
int keyboard_is_open(void) { return is_open; }
const char *keyboard_text(void) {
  static char out2[KEYBOARD_MAX + 32];
  if (!modeKey) return text;
  if (!n) return "";
  snprintf(out2, sizeof out2, "%s%s", prefixKey, text);
  return out2;
}

int keyboard_result(void) {
  int r = result;
  result = KEYBOARD_NOTHING;
  return r;
}

void keyboard_open(const char *title_text, const char *hint, int max) {
  keyboard_open_with(title_text, hint, max, NULL, NULL);
}

void keyboard_open_words(const char *title_text, const char *hint, int max) {
  keyboard_open(title_text, hint, max);
  words = 1;
}

void keyboard_open_with(const char *title_text, const char *hint, int max,
                       const char *alphabet, const char *initial) {
  int letters;
  words = 0;
  modeKey = 0; prefixKey[0] = 0; noticeKeyUntil = 0;
  alphabetCurrent = (alphabet && *alphabet) ? alphabet : NULL;
  letters = (int)strlen(alpha());
  // Columns: 6, or 13 when 7 rows of 6 are not enough (see TE_COLS_LONG),
  // or whatever makes it fit in 7 rows, up to TE_COLS_MAX.
  nCols = TE_COLS;
  if (letters > (TE_ROWS_MAX - 1) * TE_COLS) {
    nCols = TE_COLS_LONG;
    if (letters > (TE_ROWS_MAX - 1) * nCols)
      nCols = (letters + TE_ROWS_MAX - 2) / (TE_ROWS_MAX - 1);
    if (nCols > TE_COLS_MAX) nCols = TE_COLS_MAX;
  }
  // Character rows = as many as the alphabet asks for, rounding up,
  // plus the delete/clear/done one. The ceiling exists because `focusAnim` is a fixed
  // vector and because a grid taller than this does not fit on the screen.
  nRows = (letters + nCols - 1) / nCols + 1;
  if (nRows > TE_ROWS_MAX) nRows = TE_ROWS_MAX;
  if (nRows < 2) nRows = 2;
  is_open = 1;
  SDL_StartTextInput();
  row = 0; column = 0; columnBefore = 0;
  result = KEYBOARD_NOTHING;
  maxN = max > 0 && max <= KEYBOARD_MAX ? max : KEYBOARD_MAX;
  // INITIAL TEXT: editing an already registered portal must not force retyping
  // the whole address. Cut at maxN, never truncated in the middle of anything because
  // the alphabet is one byte per character.
  snprintf(text, sizeof text, "%s", initial ? initial : "");
  text[maxN] = 0;
  n = (int)strlen(text);
  snprintf(titleCurrent, sizeof titleCurrent, "%s", title_text ? title_text : "");
  snprintf(hintCurrent,   sizeof hintCurrent,   "%s", hint   ? hint   : "");
  memset(focusAnim, 0, sizeof focusAnim);
}

void keyboard_open_key(const char *title_text, const char *hint,
                         const char *prefix, int digits) {
  keyboard_open_with(title_text, hint, digits, "0123456789abcdef", NULL);
  modeKey = 1;
  snprintf(prefixKey, sizeof prefixKey, "%s", prefix ? prefix : "");
}

// Typed or pasted text. In key mode a pasted whole key ("sk_live_…") loses its
// prefix, letters are lowercased and spaces, dashes and line breaks between
// groups are dropped, so pasting from a password manager just works.
static void space(void) {   // between words, never twice
  if (n > 0 && n < maxN && text[n - 1] != ' ') { text[n++] = ' '; text[n] = 0; }
}
static void insert(const char *p) {
  if (!p) return;
  if (modeKey && prefixKey[0]) {
    const char *q = strstr(p, prefixKey);
    if (q) p = q + strlen(prefixKey);
  }
  for (; *p && n < maxN; p++) {
    char ch = modeKey ? (char)tolower((unsigned char)*p) : *p;
    if (words && ch == ' ') { text[n] = 0; space(); }
    else if (ch && strchr(alpha(), ch)) text[n++] = ch;
  }
  text[n] = 0;
}

static int columnsOf(int f) {
  int n;
  if (f >= nRows - 1) return 3 + words; // (space) / delete / clear / done
  // THE LAST CHARACTER ROW MAY BE PARTIAL: a 39-symbol alphabet fills
  // six columns in six rows and leaves three on the seventh. Without this the focus
  // would enter an empty cell and "type" the byte after the end of the string.
  n = (int)strlen(alpha()) - f * nCols;
  return n > nCols ? nCols : (n > 0 ? n : 1);
}

static GfxRect rect(int f, int c) {
  GfxRect r;
  r.y = teY() + TE_CAB + (float)f * TE_STEP;
  r.h = TE_KEY;
  if (f < nRows - 1) {
    r.x = TE_X + TE_PAD + (float)c * TE_STEP;
    r.w = TE_KEY;
  } else {
    r.w = (gradeW() - (float)(2 + words) * TE_GAP) / (float)(3 + words);
    r.x = TE_X + TE_PAD + (float)c * (r.w + TE_GAP);
  }
  return r;
}

// The label of the last row. Its keys are the only point in the modal with a
// word instead of a character, and that is why they are in the i18n table.
static const char *labelExtra(int c) {
  c -= words;
  if (c < 0) return "space";
  return c == 0 ? "apagar" : (c == 1 ? "limpar" : "pronto");
}

static void apply(void) {
  int extra = column - words;
  if (row < nRows - 1) {
    if (n < maxN) { text[n++] = alpha()[row * nCols + column]; text[n] = 0; }
    return;
  }
  if (extra < 0) { space(); return; }
  if (extra == 0) { if (n > 0) text[--n] = 0; return; }
  if (extra == 1) { n = 0; text[0] = 0; return; }
  // "pronto" (done) with an empty field confirms nothing: whoever gets there
  // without typing wanted to look at the keyboard, and closing the modal with a DONE result
  // would make the friends screen try to link an empty string.
  if (n < 1 && !modeKey) return;
  // A key that is too short is never saved: say how many are missing instead
  // of closing and showing "invalid key" in Settings with no way to fix it.
  if (modeKey && n && n != maxN) { noticeKeyUntil = SDL_GetTicks() + 4000; return; }
  is_open = 0;
  SDL_StopTextInput();
  result = KEYBOARD_READY;
}

void keyboard_event(const SDL_Event *e) {
  SDL_Keycode k;
  if (!is_open) return;
  if (e->type == SDL_TEXTINPUT) { insert(e->text.text); return; }
  if (e->type != SDL_KEYDOWN) return;
  k = e->key.keysym.sym;
  // Ctrl+V / Cmd+V from a USB or Bluetooth keyboard pastes the clipboard.
  if (k == SDLK_v && (e->key.keysym.mod & (KMOD_CTRL | KMOD_GUI))) {
    char *clip = SDL_HasClipboardText() ? SDL_GetClipboardText() : NULL;
    insert(clip); SDL_free(clip);
    return;
  }
  if (k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE ||
      k == SDLK_DELETE || e->key.keysym.scancode == NV_SCANCODE_BACK) {
    is_open = 0;
    SDL_StopTextInput();
    result = KEYBOARD_CANCELLED;
    return;
  }
  if (k == SDLK_UP) {
    if (row > 0) {
      if (row == nRows - 1) column = columnBefore;
      row--;
    }
    if (column >= columnsOf(row)) column = columnsOf(row) - 1;
    return;
  }
  if (k == SDLK_DOWN) {
    if (row + 1 < nRows) {
      if (row + 1 == nRows - 1) columnBefore = column;
      row++;
    }
    if (column >= columnsOf(row)) column = columnsOf(row) - 1;
    return;
  }
  if (k == SDLK_LEFT)  { if (column > 0) column--; return; }
  if (k == SDLK_RIGHT) { if (column + 1 < columnsOf(row)) column++; return; }
  if (words && k == SDLK_SPACE) return;   // a real keyboard: it comes as text
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) {
    if (e->key.repeat) return;   // holding OK down does not type the same letter
    apply();
    return;
  }
}

void keyboard_update(float dt, Uint32 now) {
  int f, c;
  (void)now;
  if (!is_open && anim < 0.002f) { anim = 0.0f; return; }
  anim = settings_animations_reduced()
           ? (is_open ? 1.0f : 0.0f)
           : anim_spring(anim, is_open ? 1.0f : 0.0f, dt, NV_SPRING_SCREEN);
  for (f = 0; f < nRows; f++)
    for (c = 0; c < nCols; c++) {
      float target = (is_open && f == row && c == column) ? 1.0f : 0.0f;
      focusAnim[f][c] = settings_animations_reduced()
        ? target : anim_spring(focusAnim[f][c], target, dt, NV_SPRING_FOCUS);
    }
}

void keyboard_draw(Uint32 now) {
  float a = anim_smooth(anim), dy, x, y;
  int f, c, i;
  if (anim < 0.01f) return;
  dy = (1.0f - a) * 36.0f;

  gfx_color((GfxRect){ 0, 0, NV_SCREEN_W, NV_SCREEN_H }, 0.0f, 0, 0, 0, 0.76f * anim);
  { GfxRect p = { TE_X, teY() + dy, TE_W, teH() };
    gfx_color(p, 24.0f / teH(), 0.075f, 0.078f, 0.088f, 0.99f * a); }

  x = TE_X + TE_PAD;
  y = teY() + dy + TE_PAD;
  { TxtLine t = txt_line(TXT_HEADLINE, titleCurrent, 245, 248, 255, 255);
    txt_draw_alpha(t, x, y, a); }
  // AS A BLOCK: the hint does not fit on a 504px line in Portuguese, and in the screenshot
  // it came out ending in "...que ele te...".
  if (hintCurrent[0])
    txt_block(TXT_CAPTION2, hintCurrent, 160, 164, 175,
              x, teY() + dy + TE_HINT_Y, gradeW(), 28.0f, a * 0.9f, 2);

  // WHAT WAS TYPED — in BOXES or in a LINE, and the calculation decides, not
  // the caller.
  //
  // One box per character only works while the box fits the glyph. With
  // maxN = 4 (the friend code) each box is 117 px and the row of empty slots
  // says "three missing" without needing any phrase. With maxN = 24 (the
  // public list search) the same calculation gives 9.5 px per box, and the TXT_TITLE2
  // glyph is over 30: the letters overlapped each other and the
  // owner photographed the result — three "a"s became a smudge on top of a
  // fence of little bars.
  //
  // So: a box only when it fits the glyph (TE_CX_MIN), otherwise a TEXT FIELD
  // with a cursor, which is the right form for free text of any length. And the
  // row of empty slots is not needed here — in a search there is no number of
  // characters to complete.
  if (modeKey) {
    GfxRect field = { TE_X + TE_PAD, teY() + dy + TE_BOX_Y, gradeW(), fieldH() };
    int byLine = (maxN + TE_CH_LINES - 1) / TE_CH_LINES, g, l;
    char rot[64];
    gfx_color(field, 14.0f / field.h, 1.0f, 1.0f, 1.0f, 0.07f * a);
    for (l = 0; l < TE_CH_LINES; l++) {
      float ly = field.y + 18.0f + (float)l * TE_CH_LINE, gx = field.x + 22.0f;
      for (g = 0; g < byLine; g += 4) {
        int ini = l * byLine + g, k2;
        char made_it[8] = "", missing[16] = "";
        float gw = 0.0f;
        for (k2 = 0; k2 < 4 && ini + k2 < maxN; k2++) {
          if (ini + k2 < n) made_it[strlen(made_it)] = text[ini + k2];
          else strcat(missing, "\xC2\xB7");   // middle dot, one per missing character
        }
        if (made_it[0]) {
          TxtLine t = txt_line(TXT_HEADLINE, made_it, 246, 248, 255, 255);
          txt_draw_alpha(t, gx, ly, a); gw = t.w;
        }
        if (missing[0]) {
          TxtLine t = txt_line(TXT_HEADLINE, missing, 120, 124, 134, 255);
          txt_draw_alpha(t, gx + gw, ly, a);
        }
        // Cursor before the next empty slot.
        if (ini <= n && n < ini + 4 && is_open) {
          float op = settings_animations_reduced()
                       ? 0.85f : 0.35f + 0.5f * (((now / 500) % 2) ? 0.0f : 1.0f);
          gfx_color((GfxRect){ gx + gw + 1.0f, ly + 4.0f, 3.0f, 30.0f }, 0.5f,
                  0.95f, 0.96f, 0.99f, op * a);
        }
        gx += 118.0f;
      }
    }
    if (noticeKeyUntil && SDL_GetTicks() < noticeKeyUntil)
      snprintf(rot, sizeof rot, i18n("%d more characters needed"), maxN - n);
    else
      snprintf(rot, sizeof rot, "%s  ·  %d / %d", prefixKey, n, maxN);
    { int error = noticeKeyUntil && SDL_GetTicks() < noticeKeyUntil;
      TxtLine t = txt_line(TXT_CAPTION2, rot, error ? 255 : 160, error ? 140 : 164,
                             error ? 120 : 175, 255);
      txt_draw_alpha(t, field.x + field.w - t.w - 18.0f, field.y + field.h + 8.0f, a); }
  } else if ((gradeW() - (float)(maxN - 1) * TE_CGAP) / (float)maxN >= TE_CX_MIN) {
    float bw = (gradeW() - (float)(maxN - 1) * TE_CGAP) / (float)maxN;
    float bx, by = teY() + dy + TE_BOX_Y;
    if (bw > TE_CX) bw = TE_CX;
    bx = TE_X + (TE_W - ((float)maxN * bw + (float)(maxN - 1) * TE_CGAP)) * 0.5f;
    for (i = 0; i < maxN; i++) {
      GfxRect b = { bx, by, bw, TE_CY };
      char ch[2];
      // 0.055 of the shorter side, like NV_RADIUS_CARD: gfx_color's radius is a FRACTION,
      // not pixels, and a 12 here would become a pill.
      // THE FILLED ONE MUCH LIGHTER THAN THE EMPTY ONE, for the same reason: with 0.13
      // against 0.09 for a resting key, filled and empty were the same
      // smudge at three meters.
      gfx_color(b, NV_RADIUS_CARD, 1.0f, 1.0f, 1.0f, (i < n ? 0.22f : 0.04f) * a);
      if (i < n) {
        TxtLine t;
        ch[0] = text[i]; ch[1] = 0;
        t = txt_line(TXT_TITLE2, ch, 246, 248, 255, 255);
        txt_draw_alpha(t, b.x + (b.w - t.w) * 0.5f,
                           b.y + (b.h - t.h) * 0.5f, a);
      }
      bx += bw + TE_CGAP;
    }
  } else {
    GfxRect field = { TE_X + TE_PAD, teY() + dy + TE_BOX_Y,
                      gradeW(), TE_CY };
    float tx = field.x + TE_FIELD_PAD, cursorX = tx;
    gfx_color(field, NV_RADIUS_CARD, 1.0f, 1.0f, 1.0f, 0.07f * a);
    if (n) {
      TxtLine t = txt_line(TXT_TITLE2, text, 246, 248, 255, 255);
      // TEXT WIDER THAN THE FIELD SCROLLS FROM THE END, not from the start: whoever
      // types needs to see the last letter they pressed, not the first.
      float larg = field.w - TE_FIELD_PAD * 2.0f;
      float ox = t.w > larg ? t.w - larg : 0.0f;
      gfx_crop(field.x + TE_FIELD_PAD, field.y,
                  larg, field.h);
      txt_draw_alpha(t, tx - ox, field.y + (field.h - t.h) * 0.5f, a);
      gfx_no_crop();
      cursorX = tx + (t.w - ox);
    }
    // CURSOR WITHOUT BLINKING when animations are reduced — blinking is
    // motion, and the rule holds here as it does in the rest of the app.
    { float op = settings_animations_reduced()
                   ? 0.85f
                   : 0.35f + 0.5f * (((now / 500) % 2) ? 0.0f : 1.0f);
      GfxRect cur = { cursorX + 3.0f, field.y + 22.0f, 3.0f, field.h - 44.0f };
      if (cur.x > field.x + field.w - TE_FIELD_PAD)
        cur.x = field.x + field.w - TE_FIELD_PAD;
      gfx_color(cur, 0.5f, 0.95f, 0.96f, 0.99f, op * a); }
  }

  for (f = 0; f < nRows; f++) {
    for (c = 0; c < columnsOf(f); c++) {
      float k = focusAnim[f][c];
      GfxRect base = rect(f, c);
      float esc = 1.0f + TE_SCALE * k;
      GfxRect t;
      const char *s;
      char ch[2];
      int tone;
      base.y += dy;
      t.w = base.w * esc; t.h = base.h * esc;
      t.x = base.x - (t.w - base.w) * 0.5f;
      t.y = base.y - (t.h - base.h) * 0.5f;
      // INVERTS on focus, like the search grid: at three meters, in a grid of
      // 39 equal targets, the inversion is the only contrast you see at a glance.
      gfx_color(t, NV_RADIUS_CARD, 1.0f, 1.0f, 1.0f, anim_mix(0.09f, 1.0f, k) * a);
      if (f < nRows - 1) {
        ch[0] = alpha()[f * nCols + c]; ch[1] = 0;
        s = ch;
      } else {
        s = labelExtra(c);
      }
      // THE TEXT COLOR IN A STEP and not interpolated: it is part of the key of
      // text.c's line cache, and a color per frame on 39 keys blows the
      // rasterization budget — and then the key comes out WITHOUT A GLYPH (the long note
      // is in ctxmenu.c). The step falls at k=0.5, where the background is at 0.55
      // luminance and both colors are still legible.
      tone = k >= 0.5f ? 26 : 236;
      { TxtLine l = txt_line(f < nRows - 1 ? TXT_TITLE3 : TXT_BODY,
                               s, tone, tone, tone, 255);
        txt_draw_alpha(l, t.x + (t.w - l.w) * 0.5f,
                           t.y + (t.h - l.h) * 0.5f, a); }
    }
  }

  { TxtLine t = txt_line(TXT_CAPTION2,
        "Arrows Navigate   OK Type   Back Cancel", 155, 159, 169, 255);
    txt_draw_alpha(t, x, teY() + dy + teH() - TE_PAD - t.h, a * 0.86f); }
}
