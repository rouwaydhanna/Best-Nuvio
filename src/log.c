#include "log.h"
#include "data.h"
#include "gfx.h"
#include "text.h"
#include "lang.h"
#include "layout.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

// RED KEY ON webOS: 486, CHECKED in the header of the SDK that builds the ARM
// target (SDL_webOS.h: SDL_WEBOS_SCANCODE_RED 486, in the same table from which
// layout.h took BACK=482 and BLUE=489). It is not in layout.h because this file
// does not own it; if one day blue and red end up side by side, the right place
// for both is there.
//
// What was NOT checked: whether the key reaches the app on the device. BACK
// needed a hint of its own at window creation (SDL_WEBOS_ACCESS_POLICY_KEYS_BACK)
// so as not to be swallowed by the compositor; for the colored keys there is no
// equivalent hint in SDL_webOS.h, and the profile shortcut in app.c already
// bets that BLUE arrives. If red does not open the panel on the LG TV, the most
// likely cause is that and not the number.
#define REG_SCANCODE_RED 486

// THE SAME key has to exist without a TV remote: on the Mac there is no red,
// and on Tizen red is translated by the shell (keyCode 403 -> F9) because the
// keyCode of the Samsung colored keys does not exist in the SDL table. F9 and
// not a letter: the panel is routed BEFORE all screens, and a letter would open
// the panel in the middle of someone typing in the search.
#define REG_KEY_KEYBOARD SDLK_F9

// How many bytes from the END of the file are read, and how many lines are
// kept. Reading the whole file would get worse with every minute the app is
// open, and what matters is always the end. 40 KB covers the ring's 200 lines
// even when all of them are long.
//
// REG_COL is 320 and not the width that FITS on the screen (~165 characters at
// 21px): keeping the whole line is what lets ehCrash find the "<<< SEM
// PERSISTENCIA" that lives at the END of the FPS line, which is the longest in
// the app. The line is cut on DISPLAY (txt_line_cut), not in storage — and
// that way the red mark shows up even when the text that caused it does not
// fit.
#define REG_WINDOW 40960
#define REG_MAX    200
#define REG_COL    320

// Geometry. A generous margin on purpose: on a TV with overscan a strip at the
// edges does not show, and a panel meant to be PHOTOGRAPHED cannot have its
// first column cut off.
#define REG_X    56.0f
#define REG_Y    44.0f
#define REG_W    (NV_SCREEN_W - REG_X * 2.0f)
#define REG_H    (NV_SCREEN_H - REG_Y * 2.0f)
#define REG_PAD  26.0f
#define REG_LINE_H 26.0f
// 32 and not 34, and the difference was SEEN on the C9 screen.
//
// 34 is the number the Tizen DOM panel keeps and it fit the height
// calculation — but the calculation forgot the help footer, which is drawn
// anchored to the BOTTOM of the card. With 34 the last log line ended 4 px
// before it: it does not quite overlap, and in the TV photo the two read as a
// single blur, which is precisely what a panel meant to be photographed cannot
// do. 32 gives back 52 px of slack and costs two lines.
//
// 21px body with 26 line height is still the smallest that can still be read in
// a photo of the TV — the original measurement got that right.
#define REG_VISIBLE 32

static int is_open;
static int notice;
static int noticeDecided;
// The release of the SAME press that opened/closed something here. A TRAP
// ALREADY PAID FOR IN THIS REPO: the sidebar (menu.c) decides on KEYDOWN and
// closes right there; the KEYUP of the same press arrives when it has already
// closed and leaks to the home, which opened a movie (issue #8). Every time
// this module acts on a KEYDOWN it stores the key and swallows the matching
// KEYUP.
//
// SYM AND SCANCODE, both. The webOS colored keys arrive by SCANCODE and their
// sym is probably SDLK_UNKNOWN (0) — storing only the sym would leave precisely
// the red key's press leaking, which is the only press this module handles on
// every screen.
static SDL_Keycode releaseSym;
static int releaseScan = -1;

static void swallowRelease(const SDL_Event *e) {
  releaseSym  = e->key.keysym.sym;
  releaseScan = e->key.keysym.scancode;
}

static char ring[REG_MAX][REG_COL];
static int  nLin, ini;
static int  offset;          // primeira linha visivel
static int  noSource;        // 1 = there is nowhere to read from in this build

static char raw[REG_WINDOW + 1];

const char *log_file(void) {
#ifdef __EMSCRIPTEN__
  // There is no useful file in the browser: the "file system" is MEMFS, it dies
  // on every reload, and the log is already in the console. Returning NULL makes
  // main.c skip the freopen, which is exactly what it already did for
  // NV_NO_WEBOS.
  return NULL;
#else
  static char path_str[256];
  static int resolved;
  if (!resolved) {
    const char *env = getenv("NUVIO_LOG");
    resolved = 1;
    if (env && env[0]) snprintf(path_str, sizeof path_str, "%s", env);
#if defined(__APPLE__) || defined(__ANDROID__)
    // On the Mac the log goes to the TERMINAL and stays that way: redirecting by
    // default would leave the preview mute for whoever is running tools/mac.sh,
    // which is the normal way of working here. To exercise the panel in the
    // preview:
    //     NUVIO_LOG=/tmp/nuvio.log bash tools/mac.sh
    else path_str[0] = 0;
#else
    else snprintf(path_str, sizeof path_str, "/tmp/nuvio.log");
#endif
  }
  return path_str[0] ? path_str : NULL;
#endif
}

// Cuts the URL at the HOST. See the privacy note at the top of log.h: the
// debrid key travels in the URL's PATH, and this panel shows up on the living
// room TV.
//
// It only masks when the path is 4 bytes or more, which is the size of "/…" in
// UTF-8: that way the substitution never grows the line and the memmove always
// moves left. A path of 1 to 3 bytes holds no credential.
static void mask(char *s) {
  char *p = s;
  while ((p = strstr(p, "://")) != NULL) {
    char *h = p + 3, *end_pos;
    while (*h && *h != '/' && *h != '?' && *h != ' ') h++;
    if (*h != '/' && *h != '?') { p = h; continue; }
    end_pos = h;
    while (*end_pos && *end_pos != ' ') end_pos++;
    if (end_pos - h < 4) { p = end_pos; continue; }
    memmove(h + 4, end_pos, strlen(end_pos) + 1);
    memcpy(h, "/\xe2\x80\xa6", 4);
    p = h + 4;
  }
}

// Cuts UTF-8 garbage at the END. snprintf truncates by BYTE, and a log line
// carries an accented title ("[app] assistido marcado: Coração..."): cut in the
// middle of a character, the invalid sequence reaches SDL_ttf, which returns an
// EMPTY line — the whole line is lost to save one character.
static void trimsUtf8(char *s) {
  size_t n = strlen(s), i;
  unsigned char c;
  int wants;
  if (!n) return;
  i = n;
  while (i > 0 && ((unsigned char)s[i - 1] & 0xC0) == 0x80 && n - i < 3) i--;
  if (i == 0) return;
  c = (unsigned char)s[i - 1];
  wants = c < 0x80 ? 1
       : (c & 0xE0) == 0xC0 ? 2
       : (c & 0xF0) == 0xE0 ? 3
       : (c & 0xF8) == 0xF0 ? 4 : 1;
  if ((int)(n - i + 1) < wants) s[i - 1] = 0;
}

static void push(const char *s) {
  int i = (ini + nLin) % REG_MAX;
  if (nLin == REG_MAX) { i = ini; ini = (ini + 1) % REG_MAX; }
  else nLin++;
  snprintf(ring[i], REG_COL, "%s", s);
  trimsUtf8(ring[i]);
  mask(ring[i]);
}

static const char *lineOf(int k) { return ring[(ini + k) % REG_MAX]; }

// Splits the block read into lines. `parcial` = the first line may be cut in
// the middle (the file was read from the end, not from the start) and is
// therefore discarded — half a log line confuses more than it helps.
static void slice(char *text, int partial) {
  char *p = text, *q;
  nLin = 0; ini = 0;
  if (partial) {
    q = strchr(p, '\n');
    if (!q) return;
    p = q + 1;
  }
  while (*p) {
    q = strchr(p, '\n');
    if (q) *q = 0;
    { char *end_pos = p + strlen(p);
      while (end_pos > p && (end_pos[-1] == '\r' || end_pos[-1] == ' ')) *--end_pos = 0; }
    if (*p) push(p);
    if (!q) break;
    p = q + 1;
  }
}

#ifdef __EMSCRIPTEN__
// The lines that the shell (tools/tizen-shell.html) keeps as plain text. It is
// the same list that feeds the DOM panel: there is no second capture here, only
// a second way of SHOWING.
//
// slice(-180) because what matters is the end, and because stringToUTF8 cuts
// the TAIL when the buffer does not fit — cutting the start in JS leaves in C
// exactly the last lines, which are the ones of the defect.
// Returns -1 when the list does not even exist (old shell, or the page served
// without tools/tizen-shell.html) and 0 when it exists and is empty: they are
// two different states and the panel writes different messages for each.
EM_JS(int, nv_log_js, (char *dst, int size), {
  try {
    var a = (typeof window !== "undefined") ? window.__nvLines : null;
    if (!a) return -1;
    if (!a.length) return 0;
    var t = a.slice(-180).join("\n");
    if (t.length > size - 8) t = t.slice(-(size - 8));
    stringToUTF8(t, dst, size);
    return 1;
  } catch (e) { return 0; }
});
#endif

static void load(void) {
  nLin = 0; ini = 0; offset = 0; noSource = 0;
#ifdef __EMSCRIPTEN__
  { int r;
    raw[0] = 0;
    r = nv_log_js(raw, (int)sizeof raw);
    if (r <= 0) { noSource = (r < 0); return; }
    slice(raw, 0); }
#else
  { const char *path_str = log_file();
    FILE *f;
    long size, start;
    size_t n;
    if (!path_str) { noSource = 1; return; }
    f = fopen(path_str, "rb");
    if (!f) { noSource = 1; return; }
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); noSource = 1; return; }
    size = ftell(f);
    if (size < 0) { fclose(f); noSource = 1; return; }
    start = size > (long)REG_WINDOW ? size - (long)REG_WINDOW : 0;
    fseek(f, start, SEEK_SET);
    n = fread(raw, 1, REG_WINDOW, f);
    raw[n] = 0;
    fclose(f);
    slice(raw, start > 0); }
#endif
  // Opens at the END. The defect is in the last line, never the first, and
  // scrolling 200 lines with the D-pad to get there would throw the whole panel
  // away.
  offset = nLin > REG_VISIBLE ? nLin - REG_VISIBLE : 0;
}

static void scroll(int n) {
  int max = nLin > REG_VISIBLE ? nLin - REG_VISIBLE : 0;
  offset += n;
  if (offset > max) offset = max;
  if (offset < 0) offset = 0;
}

int log_is_open(void) { return is_open; }

static void closeNotice(void) {
  if (!notice) return;
  notice = 0;
  // Saves AFTER it has been seen, not on opening: if the app dies with the card
  // on screen, the person sees the notice again — which is right. Without a
  // writable folder (data_dir() empty) this is a no-op and the notice returns
  // on the next startup; that is honest, and the log already said why there is
  // no folder.
  data_write("aviso-log.txt", "1\n");
}

void log_notice_first_turn(void) {
  char *s;
  if (noticeDecided) return;
  noticeDecided = 1;
  s = data_read("aviso-log.txt");
  if (s) { free(s); return; }
  notice = 1;
}

static int ehToggle(const SDL_Event *e) {
  if (e->key.repeat) return 0;
  if (e->key.keysym.sym == REG_KEY_KEYBOARD) return 1;
  // BLUE (489) is left out on purpose: it is already the profile shortcut in
  // app.c, and stealing the key here would silently kill that shortcut.
  if (e->key.keysym.scancode == REG_SCANCODE_RED) return 1;
  return 0;
}

static int ehBack(const SDL_Event *e) {
  SDL_Keycode k = e->key.keysym.sym;
  // webOS's BACK already arrives normalized as AC_BACK (main.c), and the Samsung
  // remote's Return too — the shell translates 10009 into Escape and main.c
  // converts it.
  return k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE ||
         e->key.keysym.scancode == NV_SCANCODE_BACK;
}

int log_event(const SDL_Event *e) {
  int ehKey = (e->type == SDL_KEYDOWN || e->type == SDL_KEYUP ||
                 e->type == SDL_TEXTINPUT);

  if (e->type == SDL_KEYUP &&
      ((releaseSym && e->key.keysym.sym == releaseSym) ||
       (releaseScan >= 0 && (int)e->key.keysym.scancode == releaseScan))) {
    releaseSym = 0;
    releaseScan = -1;
    return 1;
  }

  if (e->type == SDL_KEYDOWN && ehToggle(e)) {
    // Whoever makes the gesture no longer needs the notice that teaches it.
    closeNotice();
    if (is_open) is_open = 0;
    else { is_open = 1; load(); }
    swallowRelease(e);
    return 1;
  }

  if (!is_open && notice) {
    // CARD, not a screen: ANY key dismisses it, and the key dies here. A key lost
    // once in a lifetime is less of a nuisance than a card that stays while the
    // focus moves behind it.
    if (e->type == SDL_KEYDOWN) { closeNotice(); swallowRelease(e); return 1; }
    return ehKey;
  }

  if (!is_open) return 0;

  // From here down the panel is MODAL: no key reaches the screen behind.
  if (e->type == SDL_KEYDOWN) {
    SDL_Keycode k = e->key.keysym.sym;
    if (k == SDLK_UP) scroll(-1);
    else if (k == SDLK_DOWN) scroll(1);
    else if (k == SDLK_LEFT || k == SDLK_PAGEUP) scroll(-REG_VISIBLE);
    else if (k == SDLK_RIGHT || k == SDLK_PAGEDOWN) scroll(REG_VISIBLE);
    else if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) {
      load();
      swallowRelease(e);
    } else if (ehBack(e)) {
      is_open = 0;
      swallowRelease(e);
    }
    return 1;
  }
  return ehKey;
}

// A line that deserves the error color. Six searches per VISIBLE line, and only
// with the panel open — the Tizen DOM panel already marks errors in red and
// reading a PHOTO of the screen depends on that: in a wall of 34 monochrome
// lines nobody finds the one that matters.
//
// It is a heuristic, not a classification: C does not know which printf was an
// error. A title with "erro" in the name ("Homem de Ferro") comes out red
// without being a failure. A false positive here costs one extra colored line;
// a false negative would cost the defect's line slipping by unnoticed in a
// photo.
static int ehCrash(const char *s) {
  return strstr(s, "<<<") || strstr(s, "FALH") || strstr(s, "falh") ||
         strstr(s, "erro") || strstr(s, "Erro") || strstr(s, "ERRO");
}

static void drawPanel(void) {
  GfxRect card = { REG_X, REG_Y, REG_W, REG_H };
  float x = REG_X + REG_PAD;
  float larg = REG_W - REG_PAD * 2.0f;
  float y;
  TxtLine l;
  char t[96];
  int i, end_pos;

  // Alpha 0.94 and not 1.0: you can see there is an app behind without the text
  // losing contrast. app.c does NOT paint the interface underneath while this is
  // open (two full-screen layers bring down the TV's GPU), so what shows behind
  // is the frame's clear color.
  gfx_color(card, 0.02f, 0.0f, 0.0f, 0.0f, 0.94f);

  l = txt_line(TXT_CAPTION2, "App log", 184, 245, 192, 255);
  txt_draw(l, x, REG_Y + 20.0f);

  end_pos = offset + REG_VISIBLE;
  if (end_pos > nLin) end_pos = nLin;
  snprintf(t, sizeof t, i18n("lines %d-%d of %d"),
           nLin ? offset + 1 : 0, end_pos, nLin);
  { TxtLine p = txt_line(TXT_CAPTION2, t, 150, 152, 160, 255);
    txt_draw(p, REG_X + REG_W - REG_PAD - p.w, REG_Y + 20.0f); }

  y = REG_Y + 20.0f + l.h + 16.0f;

  if (!nLin) {
    // Absence shows up as absence, and each absence has its own sentence: "there
    // is no line yet" and "there is nowhere to read from" are different problems,
    // and a panel that merges the two sends you looking in the wrong place.
    const char *msg;
    if (!noSource) msg = "No log lines yet.";
#ifdef __EMSCRIPTEN__
    else msg = "The page did not expose the log lines. The full log is still in the browser console.";
#else
    else msg = "This build sends the log to the terminal, not to a file. To read it here, run with NUVIO_LOG pointing at a file.";
#endif
    txt_block(TXT_CAPTION, msg, 183, 186, 194, x, y, larg, 32.0f, 1.0f, 3);
  }
  for (i = offset; i < end_pos; i++) {
    const char *s = lineOf(i);
    int crash = ehCrash(s);
    // txt_line_cut and not txt_line: a log line has no guaranteed length, and
    // a 320-character texture would exceed the panel width (and the old GPU's
    // texture ceiling) without saying anything.
    l = txt_line_cut(TXT_CAPTION2, s,
                        crash ? 255 : 184, crash ? 139 : 245, crash ? 122 : 192,
                        255, larg);
    txt_draw(l, x, y);
    y += REG_LINE_H;
  }

  l = txt_line(TXT_CAPTION2,
                "↑ ↓  scroll   ·   ← →  page   ·   OK  refresh   ·   Back  close",
                150, 152, 160, 255);
  txt_draw(l, x, REG_Y + REG_H - REG_PAD - l.h);
}

// The notice text changes per MANUFACTURER, and the app knows which target it
// is on: the Tizen target is always Emscripten, and the rest is webOS (or the
// Mac, which is its preview). Showing both instructions together would force
// the person to work out which one is theirs — and a wrong instruction about
// their own remote is worse than no instruction.
//
// WHAT THESE SENTENCES CLAIM, and why. On the Samsung remote it was checked
// that the colors are not physical buttons on the newer models: they share the
// button below the power button with the numbers, and show up in a row on the
// screen after pressing it (sources diverge between "hold" and "press several
// times", so the sentence covers both). On the LG remote it was NOT possible to
// confirm on which models the row of colored keys exists — each year's Magic
// Remote has a different design — and that is why the sentence says the red is
// in that row "when the remote has one", without promising that it does.
static void drawNotice(void) {
  const float w = 1180.0f, h = 348.0f;
  GfxRect card = { (NV_SCREEN_W - w) * 0.5f, NV_SCREEN_H - NV_MARGIN_Y - h, w, h };
  float x = card.x + 34.0f;
  float larg = w - 68.0f;
  float y = card.y + 34.0f;
  TxtLine l;

  gfx_color(card, 0.05f, 0.043f, 0.047f, 0.055f, 0.97f);

  l = txt_line(TXT_HEADLINE, "View the app log on the TV", 255, 255, 255, 255);
  txt_draw(l, x, y);
  y += l.h + 22.0f;

  y += txt_block(TXT_BODY,
#ifdef __EMSCRIPTEN__
                 "Press the red button on the remote to open and close the log. On newer Samsung remotes red is not a button: press (or hold) the numbers-and-colours button below the power key until the colour row appears on screen.",
#else
                 "Press the red button on the remote to open and close the log. On LG remotes it is in the row of coloured buttons, when the remote has that row.",
#endif
                 232, 234, 240, x, y, larg, 34.0f, 1.0f, 4);
  y += 16.0f;

  y += txt_block(TXT_CAPTION2,
#ifdef __EMSCRIPTEN__
                 "On the LG TV it is the red button on the remote. If the screen freezes and red does not respond, the green button shows the startup panel.",
#else
                 "On the Samsung TV red comes from the numbers-and-colours button, below the power key.",
#endif
                 150, 152, 160, x, y, larg, 28.0f, 1.0f, 3);
  y += 16.0f;

  l = txt_line(TXT_CAPTION2, "OK or Back to dismiss this notice",
                183, 186, 194, 255);
  txt_draw(l, x, y);
}

void log_draw(void) {
  if (!is_open && !notice) return;
  // CLIP TURNED OFF BEFORE DRAWING. Every caller of gfx_crop balances it
  // with gfx_no_crop, but that is an invariant nobody checks — and
  // main.c already pays one call per frame for the same reason before glClear.
  // Here it matters even more: if a screen forgot to leave the clip on, the only
  // symptom would be the DIAGNOSTIC panel not appearing, which sends you looking
  // for the defect in the wrong place. One call, and only with the panel up.
  gfx_no_crop();
  if (is_open) drawPanel();
  else drawNotice();
}
