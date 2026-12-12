// Magic Remote pointer: state, hit-test and cursor. See pointer.h.
#include "pointer.h"
#include "gfx.h"
#include "layout.h"
#include <stdio.h>
#include <string.h>
#include <math.h>
#if !defined(__APPLE__) && !defined(__EMSCRIPTEN__) && !defined(__ANDROID__)
#include <dlfcn.h>
#define NV_PONT_WEBOS 1
#endif

// Synthetic scancodes from SDL_webOS.h (openlgtv SDK). Transcribed because
// the SDK header isn't included in the Mac build nor in the Samsung one.
#define PONT_SC_CURSOR_SHOW 484
#define PONT_SC_CURSOR_HIDE 485

#define PONT_MAX_TARGETS   512
// After this much time idle, the cursor disappears. The system's on webOS
// also sleeps by itself (SDL_WEBOS_CURSOR_SLEEP_TIME); this one is the app's.
#define PONT_SLEEPS_MS    4000
// Window in which a key OK and a click are THE SAME press. It isn't proven
// whether webOS sends both when the cursor is on screen; if it does, without
// this the OK would count twice (open and already play).
#define PONT_DEDUPE_MS   150
// How long the target under the cursor must stay still before hover can
// switch focus. See `contentMovedEm`.
#define PONT_SETTLES_MS  150
#define PONT_RUNS_MS      70

static PointerTarget list[2][PONT_MAX_TARGETS];
static int nList[2];
static int writes = 0;          // the one this frame's drawing fills
static int ready  = 1;          // the previous frame's, which the hit-test reads

static float px = NV_SCREEN_W * 0.5f, py = NV_SCREEN_H * 0.5f;
static int visible = 0;
static Uint32 lastMov = 0;
static int windowW = 0, windowH = 0;
static Uint32 (*clock_)(void) = NULL;

// Identity of the target the hover focused last. A target is "the same"
// between frames by the functions and the two integers — the rectangle changes
// (scroll, focus scale) and doesn't work as a key.
typedef struct { PointerFn focus_on, enable; int a, b; int ok; float cx, cy; } Ident;
static Ident hover;
// THE CONTENT MOVES UNDER THE STILL CURSOR. Focusing a home row scrolls the
// page to it; the next card rises under the cursor and, on the hand's next
// micro-movement, would be focused — which scrolls again. Without a brake the
// page descends on its own. While the target focused by hover is moving on
// screen (scroll, expansion), hover doesn't switch targets.
static Uint32 contentMovedEm = 0;

static int okPending = 0;          // KEYDOWN RETURN entregue, falta o KEYUP
static int backPending = 0;
static Ident enablePending;
static Uint32 clickEm = 0, okKeyEm = 0;
static int swallowClickReleased = 0, swallowOkReleased = 0;
static Uint32 runsEm = 0;

static int loggedInKind[8];

#ifdef NV_PONT_WEBOS
static SDL_bool (*cursorSystem)(SDL_bool) = NULL;
#endif

static Uint32 nowMs(void) { return clock_ ? clock_() : SDL_GetTicks(); }

void pointer_test_clock(Uint32 (*fn)(void)) { clock_ = fn; }
void pointer_test_window(int w, int h) { windowW = w; windowH = h; }

float pointer_x(void) { return px; }
float pointer_y(void) { return py; }
int pointer_active(void) { return visible; }

// INPUT DIAGNOSTICS (#99, second round). On the C9 the 484/485 notices and
// the wheel arrived, and NO movement or click. To know what the LG's SDL
// actually delivers, every non-key event goes to the log for 30 s after
// startup and for 30 s after each 484 — with a cap, so as not to drown it.
static Uint32 diagUntil = 30000;
static int diagN;
static const char *nameKind(Uint32 t) {
  switch (t) {
    case SDL_MOUSEMOTION: return "MOUSEMOTION";
    case SDL_MOUSEBUTTONDOWN: return "MOUSEBUTTONDOWN";
    case SDL_MOUSEBUTTONUP: return "MOUSEBUTTONUP";
    case SDL_MOUSEWHEEL: return "MOUSEWHEEL";
    case SDL_FINGERDOWN: return "FINGERDOWN";
    case SDL_FINGERUP: return "FINGERUP";
    case SDL_FINGERMOTION: return "FINGERMOTION";
    case SDL_WINDOWEVENT: return "WINDOWEVENT";
    case SDL_SYSWMEVENT: return "SYSWMEVENT";
    case SDL_TEXTINPUT: return "TEXTINPUT";
    case SDL_TEXTEDITING: return "TEXTEDITING";
    case SDL_KEYDOWN: return "KEYDOWN";
    case SDL_KEYUP: return "KEYUP";
    default: return "?";
  }
}
void pointer_diag(const SDL_Event *e) {
  Uint32 now = SDL_GetTicks();
  if (e->type == SDL_KEYDOWN &&
      (int)e->key.keysym.scancode == PONT_SC_CURSOR_SHOW) diagUntil = now + 30000;
  if (now > diagUntil || diagN >= 400) return;
  if (e->type == SDL_KEYDOWN || e->type == SDL_KEYUP) {
    int sc = (int)e->key.keysym.scancode;
    if (sc != PONT_SC_CURSOR_SHOW && sc != PONT_SC_CURSOR_HIDE &&
        e->key.keysym.sym != SDLK_RETURN) return;
  }
  if (e->type == SDL_MOUSEMOTION) {
    static int nMov;
    if (++nMov > 30) return;
  }
  diagN++;
  switch (e->type) {
    case SDL_MOUSEMOTION:
      printf("[pointer-diag] t=%u MOUSEMOTION win=%u which=%u x=%d y=%d rel=%d,%d state=%u\n",
             now, e->motion.windowID, e->motion.which, e->motion.x, e->motion.y,
             e->motion.xrel, e->motion.yrel, e->motion.state); break;
    case SDL_MOUSEBUTTONDOWN: case SDL_MOUSEBUTTONUP:
      printf("[pointer-diag] t=%u %s win=%u which=%u button=%d x=%d y=%d\n",
             now, nameKind(e->type), e->button.windowID, e->button.which,
             e->button.button, e->button.x, e->button.y); break;
    case SDL_MOUSEWHEEL: {
      int mx = -1, my = -1; Uint32 b = SDL_GetMouseState(&mx, &my);
      SDL_Window *f = SDL_GetMouseFocus();
      printf("[pointer-diag] t=%u MOUSEWHEEL win=%u which=%u x=%d y=%d mouse_state=%d,%d buttons=%u focus=%p\n",
             now, e->wheel.windowID, e->wheel.which, e->wheel.x, e->wheel.y,
             mx, my, b, (void *)f); break; }
    case SDL_FINGERDOWN: case SDL_FINGERUP: case SDL_FINGERMOTION:
      printf("[pointer-diag] t=%u %s x=%.3f y=%.3f\n", now, nameKind(e->type),
             e->tfinger.x, e->tfinger.y); break;
    case SDL_WINDOWEVENT:
      printf("[pointer-diag] t=%u WINDOWEVENT sub=%d d1=%d d2=%d\n", now,
             e->window.event, e->window.data1, e->window.data2); break;
    case SDL_KEYDOWN: case SDL_KEYUP: {
      int mx = -1, my = -1; SDL_GetMouseState(&mx, &my);
      printf("[pointer-diag] t=%u %s sc=%d sym=%d mouse_state=%d,%d\n", now,
             nameKind(e->type), (int)e->key.keysym.scancode, (int)e->key.keysym.sym, mx, my);
      break; }
    default:
      printf("[pointer-diag] t=%u type=0x%x (%s)\n", now, e->type, nameKind(e->type));
  }
  fflush(stdout);
}

void pointer_start(void) {
  nList[0] = nList[1] = 0;
  visible = 0;
  memset(&hover, 0, sizeof hover);
  { SDL_Window *w = SDL_GL_GetCurrentWindow();
    int ww = 0, wh = 0, dw = 0, dh = 0;
    if (w) { SDL_GetWindowSize(w, &ww, &wh); SDL_GL_GetDrawableSize(w, &dw, &dh); }
    printf("[pointer] window=%dx%d drawable=%dx%d touch=%d\n", ww, wh, dw, dh,
           SDL_GetNumTouchDevices()); }
#ifdef NV_PONT_WEBOS
  // dlopen(NULL) = the process itself: SDL is already loaded, what we want to
  // know is whether THIS firmware exports it. (RTLD_DEFAULT would need
  // _GNU_SOURCE.)
  { void *me = dlopen(NULL, RTLD_NOW);
    if (me) *(void **)(&cursorSystem) = dlsym(me, "SDL_webOSCursorVisibility"); }
  printf("[pointer] ShowCursor=%d\n", SDL_ShowCursor(SDL_QUERY));
  printf("[pointer] SDL_webOSCursorVisibility: %s\n",
         cursorSystem ? "present" : "missing");
  { SDL_bool (*panel)(int *, int *) = NULL;
    void *me = dlopen(NULL, RTLD_NOW);
    int pw = 0, ph = 0;
    if (me) *(void **)(&panel) = dlsym(me, "SDL_webOSGetPanelResolution");
    if (panel) panel(&pw, &ph);
    printf("[pointer] panel=%dx%d\n", pw, ph); }
  fflush(stdout);
#endif
}

static void hide(const char *because) {
  if (!visible) return;
  visible = 0;
  hover.ok = 0;
  (void)because;
#ifdef NV_PONT_WEBOS
  // Same gesture as RetroArch: arrow pressed, system cursor off too.
  if (cursorSystem) cursorSystem(SDL_FALSE);
#endif
}

static void first(int kind, const char *name_str, int x, int y) {
  if (kind < 0 || kind >= 8 || loggedInKind[kind]) return;
  loggedInKind[kind] = 1;
  printf("[pointer] first event type=%s x=%d y=%d -> logical %.0f,%.0f\n",
         name_str, x, y, px, py);
  fflush(stdout);
}

// Window -> logical. The layout is ALWAYS 1920x1080; the window on the Mac may
// be smaller than that (small screen) and on the TV it is 1920x1080 for real.
static void convert(Uint32 windowId, int x, int y) {
  int w = windowW, h = windowH;
  if (w <= 0 || h <= 0) {
    SDL_Window *win = SDL_GetWindowFromID(windowId);
    if (!win) win = SDL_GetMouseFocus();
    if (win) SDL_GetWindowSize(win, &w, &h);
    if (w <= 0 || h <= 0) { w = (int)NV_SCREEN_W; h = (int)NV_SCREEN_H; }
  }
  px = (float)x * NV_SCREEN_W / (float)w;
  py = (float)y * NV_SCREEN_H / (float)h;
  if (px < 0) px = 0;
  if (px > NV_SCREEN_W - 1) px = NV_SCREEN_W - 1;
  if (py < 0) py = 0;
  if (py > NV_SCREEN_H - 1) py = NV_SCREEN_H - 1;
}

int pointer_find(const PointerTarget *v, int n, float x, float y) {
  for (int i = n - 1; i >= 0; i--)
    if (x >= v[i].x && x < v[i].x + v[i].w && y >= v[i].y && y < v[i].y + v[i].h)
      return i;
  return -1;
}

static int same(const Ident *id, const PointerTarget *al) {
  return id->ok && id->focus_on == al->focus_on && id->enable == al->enable &&
         id->a == al->a && id->b == al->b;
}
static void store(Ident *id, const PointerTarget *al) {
  id->ok = 1; id->focus_on = al->focus_on; id->enable = al->enable;
  id->a = al->a; id->b = al->b;
  id->cx = al->x + al->w * 0.5f; id->cy = al->y + al->h * 0.5f;
}

static void keycode(void (*deliver)(const SDL_Event *), Uint32 kind, SDL_Keycode k) {
  SDL_Event t; SDL_zero(t);
  t.type = kind; t.key.keysym.sym = k;
  t.key.state = kind == SDL_KEYDOWN ? SDL_PRESSED : SDL_RELEASED;
  deliver(&t);
}

// Trail to check on the TV (/tmp/nuvio.log) without drowning the log: the
// session's first focus changes and clicks, with the target and how many
// there were in the list.
static int nTrail;
static void trail(const char *o_that, const PointerTarget *al, int n) {
  if (nTrail >= 40) return;
  nTrail++;
  if (al) printf("[pointer] %s a=%d b=%d at %.0f,%.0f (target %.0f,%.0f %.0fx%.0f; %d targets)\n",
                 o_that, al->a, al->b, px, py, al->x, al->y, al->w, al->h, n);
  else    printf("[pointer] %s no target at %.0f,%.0f (%d targets)\n", o_that, px, py, n);
  fflush(stdout);
}

static void move(void) {
  const PointerTarget *v = list[ready];
  int i = pointer_find(v, nList[ready], px, py);
  if (i < 0 || same(&hover, &v[i])) return;
  if (contentMovedEm && nowMs() - contentMovedEm < PONT_SETTLES_MS) return;
  store(&hover, &v[i]);
  if (v[i].focus_on) { trail("foco", &v[i], nList[ready]); v[i].focus_on(v[i].a, v[i].b); }
}

int pointer_event(const SDL_Event *e, void (*deliver)(const SDL_Event *)) {
  Uint32 now = nowMs();
  switch (e->type) {
    case SDL_MOUSEMOTION:
      if (e->motion.which == SDL_TOUCH_MOUSEID) return 0;
      convert(e->motion.windowID, e->motion.x, e->motion.y);
      first(0, "movimento", e->motion.x, e->motion.y);
      lastMov = now;
      if (!visible) { visible = 1; hover.ok = 0; }
      move();
      return 1;

    case SDL_MOUSEBUTTONDOWN: {
      if (e->button.which == SDL_TOUCH_MOUSEID) return 0;
      convert(e->button.windowID, e->button.x, e->button.y);
      first(1, "clique", e->button.x, e->button.y);
      lastMov = now;
      visible = 1;
      if (e->button.button == SDL_BUTTON_RIGHT) {
        // There is no right button on the Magic Remote; on the Mac it is Back, which
        // is what's missing to test without a keyboard.
        keycode(deliver, SDL_KEYDOWN, SDLK_AC_BACK); backPending = 1;
        return 1;
      }
      if (e->button.button != SDL_BUTTON_LEFT) return 1;
      if (okKeyEm && now - okKeyEm < PONT_DEDUPE_MS) { swallowClickReleased = 1; return 1; }
      clickEm = now;
      { const PointerTarget *v = list[ready];
        int n = nList[ready];
        int i = pointer_find(v, n, px, py);
        trail("clique", i >= 0 ? &v[i] : NULL, n);
        enablePending.ok = 0;
        if (i >= 0 && v[i].enable) { store(&enablePending, &v[i]); return 1; }
        // A target with neither of the two functions is a BULKHEAD: a sheet's body
        // absorbs the click on empty space instead of letting it fall onto the
        // background that closes.
        if (i >= 0 && !v[i].focus_on) return 1;
        if (i >= 0) {
          if (!same(&hover, &v[i])) store(&hover, &v[i]);
          if (v[i].focus_on) v[i].focus_on(v[i].a, v[i].b);
        }
        // No target: only counts as OK in a layer that registers nothing. In one
        // that does register, clicking on empty space must not trigger the
        // focused item.
        if (i >= 0 || n == 0) {
          keycode(deliver, SDL_KEYDOWN, SDLK_RETURN);
          okPending = 1;
        } }
      return 1;
    }

    case SDL_MOUSEBUTTONUP:
      if (e->button.which == SDL_TOUCH_MOUSEID) return 0;
      convert(e->button.windowID, e->button.x, e->button.y);
      if (backPending && e->button.button == SDL_BUTTON_RIGHT) {
        backPending = 0; keycode(deliver, SDL_KEYUP, SDLK_AC_BACK); return 1;
      }
      if (e->button.button != SDL_BUTTON_LEFT) return 1;
      if (swallowClickReleased) { swallowClickReleased = 0; return 1; }
      if (okPending) { okPending = 0; keycode(deliver, SDL_KEYUP, SDLK_RETURN); }
      if (enablePending.ok) {
        const PointerTarget *v = list[ready];
        int i = pointer_find(v, nList[ready], px, py);
        Ident id = enablePending;
        enablePending.ok = 0;
        if (i >= 0 && same(&id, &v[i])) v[i].enable(v[i].a, v[i].b);
      }
      return 1;

    case SDL_MOUSEWHEEL: {
      int dy = e->wheel.y, dx = e->wheel.x;
      first(2, "rodinha", dx, dy);
      if (e->wheel.direction == SDL_MOUSEWHEEL_FLIPPED) { dy = -dy; dx = -dx; }
      // One step per notch, with a brake: the Mac trackpad sends dozens of
      // events per gesture and each would become an arrow.
      if (now - runsEm < PONT_RUNS_MS) return 1;
      if (!dy && !dx) return 1;
      runsEm = now;
      { SDL_Keycode k = dy > 0 ? SDLK_UP : dy < 0 ? SDLK_DOWN
                      : dx > 0 ? SDLK_RIGHT : SDLK_LEFT;
        keycode(deliver, SDL_KEYDOWN, k);
        keycode(deliver, SDL_KEYUP, k); }
      return 1;
    }

    case SDL_KEYDOWN:
    case SDL_KEYUP: {
      int sc = (int)e->key.keysym.scancode;
      SDL_Keycode k = e->key.keysym.sym;
      if (sc == PONT_SC_CURSOR_SHOW || sc == PONT_SC_CURSOR_HIDE) {
        // System notice, not a key: no screen should see it.
        if (e->type == SDL_KEYDOWN) {
          first(sc == PONT_SC_CURSOR_SHOW ? 3 : 4,
                   sc == PONT_SC_CURSOR_SHOW ? "cursor-mostrou" : "cursor-escondeu",
                   sc, 0);
          if (sc == PONT_SC_CURSOR_HIDE) { visible = 1; hide("sistema"); }
          else { visible = 1; lastMov = now; hover.ok = 0; }
        }
        return 1;
      }
      if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
        if (e->type == SDL_KEYDOWN) {
          if (e->key.repeat) return swallowOkReleased;
          if (okPending || (clickEm && now - clickEm < PONT_DEDUPE_MS)) {
            swallowOkReleased = 1; return 1;
          }
          okKeyEm = now;
          return 0;
        }
        if (swallowOkReleased) { swallowOkReleased = 0; return 1; }
        return 0;
      }
      if (e->type == SDL_KEYDOWN &&
          (k == SDLK_UP || k == SDLK_DOWN || k == SDLK_LEFT || k == SDLK_RIGHT))
        hide("seta");
      return 0;
    }
    default:
      return 0;
  }
}

void pointer_frame(Uint32 now) {
  nList[writes] = 0;
#ifndef NV_PONT_WEBOS
  // On webOS it is the system that puts the cursor to sleep, and it warns with
  // the 485; a clock of our own here would turn hover off with the arrow still
  // on screen.
  if (visible && now - lastMov > PONT_SLEEPS_MS && !okPending) hide("parado");
#else
  (void)now;
#endif
}

// Closes the frame: the list the drawing just built becomes the one the
// NEXT loop's events consult — it is what is on screen when the hand moves.
static void closeFrame(void) {
  Uint32 now = nowMs();
  ready = writes;
  writes ^= 1;
  nList[writes] = 0;
  // Is the target that hover focused still where it was?
  if (visible && hover.ok) {
    const PointerTarget *v = list[ready];
    int found = 0;
    for (int i = nList[ready] - 1; i >= 0; i--)
      if (same(&hover, &v[i])) {
        float cx = v[i].x + v[i].w * 0.5f, cy = v[i].y + v[i].h * 0.5f;
        if (fabsf(cx - hover.cx) > 3.0f || fabsf(cy - hover.cy) > 3.0f)
          contentMovedEm = now;
        hover.cx = cx; hover.cy = cy;
        found = 1;
        break;
      }
    // It's gone (scrolled out, a sheet opened on top): one brake only, and the
    // identity goes away — kept, it would lock hover forever.
    if (!found) { contentMovedEm = now; hover.ok = 0; }
  }
}

void pointer_target(float x, float y, float w, float h,
                   PointerFn focus_on, PointerFn enable, int a, int b) {
  PointerTarget *al;
  if (!visible) return;
  if (w <= 0 || h <= 0 || nList[writes] >= PONT_MAX_TARGETS) return;
  al = &list[writes][nList[writes]++];
  al->x = x; al->y = y; al->w = w; al->h = h;
  al->focus_on = focus_on; al->enable = enable; al->a = a; al->b = b;
}

void pointer_layer(void) {
  if (!visible) return;
  nList[writes] = 0;
}

void pointer_draw(void) {
  float g, d, about;
  if (!visible) { closeFrame(); return; }
#ifdef NV_PONT_WEBOS
  // The arrow on webOS is the system's (main.c leaves SDL_ShowCursor on:
  // without it the LG's SDL doesn't deliver movement). Drawing another would
  // be a double cursor.
  closeFrame();
  return;
#endif
  // The cursor must not inherit the clip or the group fade from whoever drew
  // last (the home rows leave both on).
  g = gfx_opacity_group;
  gfx_opacity_group = 1.0f;
  gfx_no_crop();
  about = pointer_find(list[writes], nList[writes], px, py) >= 0 ? 1.0f : 0.0f;
  d = 26.0f + 6.0f * about;
  gfx_color((GfxRect){ px - d * 0.5f - 3.0f, py - d * 0.5f - 1.0f, d + 6.0f, d + 6.0f },
          0.5f, 0, 0, 0, 0.45f);
  gfx_color((GfxRect){ px - d * 0.5f, py - d * 0.5f, d, d }, 0.5f, 1, 1, 1, 0.96f);
  d -= 10.0f;
  gfx_color((GfxRect){ px - d * 0.5f, py - d * 0.5f, d, d }, 0.5f,
          0.10f, 0.11f, 0.13f, 0.30f + 0.5f * about);
  gfx_opacity_group = g;
  closeFrame();
}
