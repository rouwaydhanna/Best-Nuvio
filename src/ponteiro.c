// Magic Remote pointer: state, hit-test and cursor. See ponteiro.h.
#include "ponteiro.h"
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

#define PONT_MAX_ALVOS   512
// After this much time idle, the cursor disappears. The system's on webOS
// also sleeps by itself (SDL_WEBOS_CURSOR_SLEEP_TIME); this one is the app's.
#define PONT_DORME_MS    4000
// Window in which a key OK and a click are THE SAME press. It isn't proven
// whether webOS sends both when the cursor is on screen; if it does, without
// this the OK would count twice (open and already play).
#define PONT_DEDUPE_MS   150
// How long the target under the cursor must stay still before hover can
// switch focus. See `conteudoMexeuEm`.
#define PONT_ASSENTA_MS  150
#define PONT_RODA_MS      70

static PonteiroAlvo lista[2][PONT_MAX_ALVOS];
static int nLista[2];
static int escreve = 0;          // the one this frame's drawing fills
static int pronto  = 1;          // the previous frame's, which the hit-test reads

static float px = NV_TELA_W * 0.5f, py = NV_TELA_H * 0.5f;
static int visivel = 0;
static Uint32 ultimoMov = 0;
static int janelaW = 0, janelaH = 0;
static Uint32 (*relogio)(void) = NULL;

// Identity of the target the hover focused last. A target is "the same"
// between frames by the functions and the two integers — the rectangle changes
// (scroll, focus scale) and doesn't work as a key.
typedef struct { PonteiroFn focar, ativar; int a, b; int ok; float cx, cy; } Ident;
static Ident hover;
// THE CONTENT MOVES UNDER THE STILL CURSOR. Focusing a home row scrolls the
// page to it; the next card rises under the cursor and, on the hand's next
// micro-movement, would be focused — which scrolls again. Without a brake the
// page descends on its own. While the target focused by hover is moving on
// screen (scroll, expansion), hover doesn't switch targets.
static Uint32 conteudoMexeuEm = 0;

static int okPendente = 0;          // KEYDOWN RETURN entregue, falta o KEYUP
static int voltarPendente = 0;
static Ident ativarPendente;
static Uint32 cliqueEm = 0, okTeclaEm = 0;
static int engolirCliqueSolto = 0, engolirOkSolto = 0;
static Uint32 rodaEm = 0;

static int logouTipo[8];

#ifdef NV_PONT_WEBOS
static SDL_bool (*cursorSistema)(SDL_bool) = NULL;
#endif

static Uint32 agoraMs(void) { return relogio ? relogio() : SDL_GetTicks(); }

void ponteiro_teste_relogio(Uint32 (*fn)(void)) { relogio = fn; }
void ponteiro_teste_janela(int w, int h) { janelaW = w; janelaH = h; }

float ponteiro_x(void) { return px; }
float ponteiro_y(void) { return py; }
int ponteiro_ativo(void) { return visivel; }

// INPUT DIAGNOSTICS (#99, second round). On the C9 the 484/485 notices and
// the wheel arrived, and NO movement or click. To know what the LG's SDL
// actually delivers, every non-key event goes to the log for 30 s after
// startup and for 30 s after each 484 — with a cap, so as not to drown it.
static Uint32 diagAte = 30000;
static int diagN;
static const char *nomeTipo(Uint32 t) {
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
void ponteiro_diag(const SDL_Event *e) {
  Uint32 agora = SDL_GetTicks();
  if (e->type == SDL_KEYDOWN &&
      (int)e->key.keysym.scancode == PONT_SC_CURSOR_SHOW) diagAte = agora + 30000;
  if (agora > diagAte || diagN >= 400) return;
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
      printf("[ponteiro-diag] t=%u MOUSEMOTION win=%u which=%u x=%d y=%d rel=%d,%d estado=%u\n",
             agora, e->motion.windowID, e->motion.which, e->motion.x, e->motion.y,
             e->motion.xrel, e->motion.yrel, e->motion.state); break;
    case SDL_MOUSEBUTTONDOWN: case SDL_MOUSEBUTTONUP:
      printf("[ponteiro-diag] t=%u %s win=%u which=%u botao=%d x=%d y=%d\n",
             agora, nomeTipo(e->type), e->button.windowID, e->button.which,
             e->button.button, e->button.x, e->button.y); break;
    case SDL_MOUSEWHEEL: {
      int mx = -1, my = -1; Uint32 b = SDL_GetMouseState(&mx, &my);
      SDL_Window *f = SDL_GetMouseFocus();
      printf("[ponteiro-diag] t=%u MOUSEWHEEL win=%u which=%u x=%d y=%d estado_mouse=%d,%d botoes=%u foco=%p\n",
             agora, e->wheel.windowID, e->wheel.which, e->wheel.x, e->wheel.y,
             mx, my, b, (void *)f); break; }
    case SDL_FINGERDOWN: case SDL_FINGERUP: case SDL_FINGERMOTION:
      printf("[ponteiro-diag] t=%u %s x=%.3f y=%.3f\n", agora, nomeTipo(e->type),
             e->tfinger.x, e->tfinger.y); break;
    case SDL_WINDOWEVENT:
      printf("[ponteiro-diag] t=%u WINDOWEVENT sub=%d d1=%d d2=%d\n", agora,
             e->window.event, e->window.data1, e->window.data2); break;
    case SDL_KEYDOWN: case SDL_KEYUP: {
      int mx = -1, my = -1; SDL_GetMouseState(&mx, &my);
      printf("[ponteiro-diag] t=%u %s sc=%d sym=%d estado_mouse=%d,%d\n", agora,
             nomeTipo(e->type), (int)e->key.keysym.scancode, (int)e->key.keysym.sym, mx, my);
      break; }
    default:
      printf("[ponteiro-diag] t=%u tipo=0x%x (%s)\n", agora, e->type, nomeTipo(e->type));
  }
  fflush(stdout);
}

void ponteiro_iniciar(void) {
  nLista[0] = nLista[1] = 0;
  visivel = 0;
  memset(&hover, 0, sizeof hover);
  { SDL_Window *w = SDL_GL_GetCurrentWindow();
    int ww = 0, wh = 0, dw = 0, dh = 0;
    if (w) { SDL_GetWindowSize(w, &ww, &wh); SDL_GL_GetDrawableSize(w, &dw, &dh); }
    printf("[ponteiro] janela=%dx%d drawable=%dx%d toque=%d\n", ww, wh, dw, dh,
           SDL_GetNumTouchDevices()); }
#ifdef NV_PONT_WEBOS
  // dlopen(NULL) = the process itself: SDL is already loaded, what we want to
  // know is whether THIS firmware exports it. (RTLD_DEFAULT would need
  // _GNU_SOURCE.)
  { void *eu = dlopen(NULL, RTLD_NOW);
    if (eu) *(void **)(&cursorSistema) = dlsym(eu, "SDL_webOSCursorVisibility"); }
  printf("[ponteiro] ShowCursor=%d\n", SDL_ShowCursor(SDL_QUERY));
  printf("[ponteiro] SDL_webOSCursorVisibility: %s\n",
         cursorSistema ? "presente" : "ausente");
  { SDL_bool (*painel)(int *, int *) = NULL;
    void *eu = dlopen(NULL, RTLD_NOW);
    int pw = 0, ph = 0;
    if (eu) *(void **)(&painel) = dlsym(eu, "SDL_webOSGetPanelResolution");
    if (painel) painel(&pw, &ph);
    printf("[ponteiro] painel=%dx%d\n", pw, ph); }
  fflush(stdout);
#endif
}

static void esconder(const char *porque) {
  if (!visivel) return;
  visivel = 0;
  hover.ok = 0;
  (void)porque;
#ifdef NV_PONT_WEBOS
  // Same gesture as RetroArch: arrow pressed, system cursor off too.
  if (cursorSistema) cursorSistema(SDL_FALSE);
#endif
}

static void primeiro(int tipo, const char *nome, int x, int y) {
  if (tipo < 0 || tipo >= 8 || logouTipo[tipo]) return;
  logouTipo[tipo] = 1;
  printf("[ponteiro] primeiro evento tipo=%s x=%d y=%d -> logico %.0f,%.0f\n",
         nome, x, y, px, py);
  fflush(stdout);
}

// Window -> logical. The layout is ALWAYS 1920x1080; the window on the Mac may
// be smaller than that (small screen) and on the TV it is 1920x1080 for real.
static void converter(Uint32 janelaId, int x, int y) {
  int w = janelaW, h = janelaH;
  if (w <= 0 || h <= 0) {
    SDL_Window *win = SDL_GetWindowFromID(janelaId);
    if (!win) win = SDL_GetMouseFocus();
    if (win) SDL_GetWindowSize(win, &w, &h);
    if (w <= 0 || h <= 0) { w = (int)NV_TELA_W; h = (int)NV_TELA_H; }
  }
  px = (float)x * NV_TELA_W / (float)w;
  py = (float)y * NV_TELA_H / (float)h;
  if (px < 0) px = 0;
  if (px > NV_TELA_W - 1) px = NV_TELA_W - 1;
  if (py < 0) py = 0;
  if (py > NV_TELA_H - 1) py = NV_TELA_H - 1;
}

int ponteiro_achar(const PonteiroAlvo *v, int n, float x, float y) {
  for (int i = n - 1; i >= 0; i--)
    if (x >= v[i].x && x < v[i].x + v[i].w && y >= v[i].y && y < v[i].y + v[i].h)
      return i;
  return -1;
}

static int mesmo(const Ident *id, const PonteiroAlvo *al) {
  return id->ok && id->focar == al->focar && id->ativar == al->ativar &&
         id->a == al->a && id->b == al->b;
}
static void guardar(Ident *id, const PonteiroAlvo *al) {
  id->ok = 1; id->focar = al->focar; id->ativar = al->ativar;
  id->a = al->a; id->b = al->b;
  id->cx = al->x + al->w * 0.5f; id->cy = al->y + al->h * 0.5f;
}

static void tecla(void (*entregar)(const SDL_Event *), Uint32 tipo, SDL_Keycode k) {
  SDL_Event t; SDL_zero(t);
  t.type = tipo; t.key.keysym.sym = k;
  t.key.state = tipo == SDL_KEYDOWN ? SDL_PRESSED : SDL_RELEASED;
  entregar(&t);
}

// Trail to check on the TV (/tmp/nuvio.log) without drowning the log: the
// session's first focus changes and clicks, with the target and how many
// there were in the list.
static int nRastro;
static void rastro(const char *o_que, const PonteiroAlvo *al, int n) {
  if (nRastro >= 40) return;
  nRastro++;
  if (al) printf("[ponteiro] %s a=%d b=%d em %.0f,%.0f (alvo %.0f,%.0f %.0fx%.0f; %d alvos)\n",
                 o_que, al->a, al->b, px, py, al->x, al->y, al->w, al->h, n);
  else    printf("[ponteiro] %s sem alvo em %.0f,%.0f (%d alvos)\n", o_que, px, py, n);
  fflush(stdout);
}

static void mover(void) {
  const PonteiroAlvo *v = lista[pronto];
  int i = ponteiro_achar(v, nLista[pronto], px, py);
  if (i < 0 || mesmo(&hover, &v[i])) return;
  if (conteudoMexeuEm && agoraMs() - conteudoMexeuEm < PONT_ASSENTA_MS) return;
  guardar(&hover, &v[i]);
  if (v[i].focar) { rastro("foco", &v[i], nLista[pronto]); v[i].focar(v[i].a, v[i].b); }
}

int ponteiro_evento(const SDL_Event *e, void (*entregar)(const SDL_Event *)) {
  Uint32 agora = agoraMs();
  switch (e->type) {
    case SDL_MOUSEMOTION:
      if (e->motion.which == SDL_TOUCH_MOUSEID) return 0;
      converter(e->motion.windowID, e->motion.x, e->motion.y);
      primeiro(0, "movimento", e->motion.x, e->motion.y);
      ultimoMov = agora;
      if (!visivel) { visivel = 1; hover.ok = 0; }
      mover();
      return 1;

    case SDL_MOUSEBUTTONDOWN: {
      if (e->button.which == SDL_TOUCH_MOUSEID) return 0;
      converter(e->button.windowID, e->button.x, e->button.y);
      primeiro(1, "clique", e->button.x, e->button.y);
      ultimoMov = agora;
      visivel = 1;
      if (e->button.button == SDL_BUTTON_RIGHT) {
        // There is no right button on the Magic Remote; on the Mac it is Back, which
        // is what's missing to test without a keyboard.
        tecla(entregar, SDL_KEYDOWN, SDLK_AC_BACK); voltarPendente = 1;
        return 1;
      }
      if (e->button.button != SDL_BUTTON_LEFT) return 1;
      if (okTeclaEm && agora - okTeclaEm < PONT_DEDUPE_MS) { engolirCliqueSolto = 1; return 1; }
      cliqueEm = agora;
      { const PonteiroAlvo *v = lista[pronto];
        int n = nLista[pronto];
        int i = ponteiro_achar(v, n, px, py);
        rastro("clique", i >= 0 ? &v[i] : NULL, n);
        ativarPendente.ok = 0;
        if (i >= 0 && v[i].ativar) { guardar(&ativarPendente, &v[i]); return 1; }
        // A target with neither of the two functions is a BULKHEAD: a sheet's body
        // absorbs the click on empty space instead of letting it fall onto the
        // background that closes.
        if (i >= 0 && !v[i].focar) return 1;
        if (i >= 0) {
          if (!mesmo(&hover, &v[i])) guardar(&hover, &v[i]);
          if (v[i].focar) v[i].focar(v[i].a, v[i].b);
        }
        // No target: only counts as OK in a layer that registers nothing. In one
        // that does register, clicking on empty space must not trigger the
        // focused item.
        if (i >= 0 || n == 0) {
          tecla(entregar, SDL_KEYDOWN, SDLK_RETURN);
          okPendente = 1;
        } }
      return 1;
    }

    case SDL_MOUSEBUTTONUP:
      if (e->button.which == SDL_TOUCH_MOUSEID) return 0;
      converter(e->button.windowID, e->button.x, e->button.y);
      if (voltarPendente && e->button.button == SDL_BUTTON_RIGHT) {
        voltarPendente = 0; tecla(entregar, SDL_KEYUP, SDLK_AC_BACK); return 1;
      }
      if (e->button.button != SDL_BUTTON_LEFT) return 1;
      if (engolirCliqueSolto) { engolirCliqueSolto = 0; return 1; }
      if (okPendente) { okPendente = 0; tecla(entregar, SDL_KEYUP, SDLK_RETURN); }
      if (ativarPendente.ok) {
        const PonteiroAlvo *v = lista[pronto];
        int i = ponteiro_achar(v, nLista[pronto], px, py);
        Ident id = ativarPendente;
        ativarPendente.ok = 0;
        if (i >= 0 && mesmo(&id, &v[i])) v[i].ativar(v[i].a, v[i].b);
      }
      return 1;

    case SDL_MOUSEWHEEL: {
      int dy = e->wheel.y, dx = e->wheel.x;
      primeiro(2, "rodinha", dx, dy);
      if (e->wheel.direction == SDL_MOUSEWHEEL_FLIPPED) { dy = -dy; dx = -dx; }
      // One step per notch, with a brake: the Mac trackpad sends dozens of
      // events per gesture and each would become an arrow.
      if (agora - rodaEm < PONT_RODA_MS) return 1;
      if (!dy && !dx) return 1;
      rodaEm = agora;
      { SDL_Keycode k = dy > 0 ? SDLK_UP : dy < 0 ? SDLK_DOWN
                      : dx > 0 ? SDLK_RIGHT : SDLK_LEFT;
        tecla(entregar, SDL_KEYDOWN, k);
        tecla(entregar, SDL_KEYUP, k); }
      return 1;
    }

    case SDL_KEYDOWN:
    case SDL_KEYUP: {
      int sc = (int)e->key.keysym.scancode;
      SDL_Keycode k = e->key.keysym.sym;
      if (sc == PONT_SC_CURSOR_SHOW || sc == PONT_SC_CURSOR_HIDE) {
        // System notice, not a key: no screen should see it.
        if (e->type == SDL_KEYDOWN) {
          primeiro(sc == PONT_SC_CURSOR_SHOW ? 3 : 4,
                   sc == PONT_SC_CURSOR_SHOW ? "cursor-mostrou" : "cursor-escondeu",
                   sc, 0);
          if (sc == PONT_SC_CURSOR_HIDE) { visivel = 1; esconder("sistema"); }
          else { visivel = 1; ultimoMov = agora; hover.ok = 0; }
        }
        return 1;
      }
      if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
        if (e->type == SDL_KEYDOWN) {
          if (e->key.repeat) return engolirOkSolto;
          if (okPendente || (cliqueEm && agora - cliqueEm < PONT_DEDUPE_MS)) {
            engolirOkSolto = 1; return 1;
          }
          okTeclaEm = agora;
          return 0;
        }
        if (engolirOkSolto) { engolirOkSolto = 0; return 1; }
        return 0;
      }
      if (e->type == SDL_KEYDOWN &&
          (k == SDLK_UP || k == SDLK_DOWN || k == SDLK_LEFT || k == SDLK_RIGHT))
        esconder("seta");
      return 0;
    }
    default:
      return 0;
  }
}

void ponteiro_quadro(Uint32 agora) {
  nLista[escreve] = 0;
#ifndef NV_PONT_WEBOS
  // On webOS it is the system that puts the cursor to sleep, and it warns with
  // the 485; a clock of our own here would turn hover off with the arrow still
  // on screen.
  if (visivel && agora - ultimoMov > PONT_DORME_MS && !okPendente) esconder("parado");
#else
  (void)agora;
#endif
}

// Closes the frame: the list the drawing just built becomes the one the
// NEXT loop's events consult — it is what is on screen when the hand moves.
static void fecharQuadro(void) {
  Uint32 agora = agoraMs();
  pronto = escreve;
  escreve ^= 1;
  nLista[escreve] = 0;
  // Is the target that hover focused still where it was?
  if (visivel && hover.ok) {
    const PonteiroAlvo *v = lista[pronto];
    int achou = 0;
    for (int i = nLista[pronto] - 1; i >= 0; i--)
      if (mesmo(&hover, &v[i])) {
        float cx = v[i].x + v[i].w * 0.5f, cy = v[i].y + v[i].h * 0.5f;
        if (fabsf(cx - hover.cx) > 3.0f || fabsf(cy - hover.cy) > 3.0f)
          conteudoMexeuEm = agora;
        hover.cx = cx; hover.cy = cy;
        achou = 1;
        break;
      }
    // It's gone (scrolled out, a sheet opened on top): one brake only, and the
    // identity goes away — kept, it would lock hover forever.
    if (!achou) { conteudoMexeuEm = agora; hover.ok = 0; }
  }
}

void ponteiro_alvo(float x, float y, float w, float h,
                   PonteiroFn focar, PonteiroFn ativar, int a, int b) {
  PonteiroAlvo *al;
  if (!visivel) return;
  if (w <= 0 || h <= 0 || nLista[escreve] >= PONT_MAX_ALVOS) return;
  al = &lista[escreve][nLista[escreve]++];
  al->x = x; al->y = y; al->w = w; al->h = h;
  al->focar = focar; al->ativar = ativar; al->a = a; al->b = b;
}

void ponteiro_camada(void) {
  if (!visivel) return;
  nLista[escreve] = 0;
}

void ponteiro_desenhar(void) {
  float g, d, sobre;
  if (!visivel) { fecharQuadro(); return; }
#ifdef NV_PONT_WEBOS
  // The arrow on webOS is the system's (main.c leaves SDL_ShowCursor on:
  // without it the LG's SDL doesn't deliver movement). Drawing another would
  // be a double cursor.
  fecharQuadro();
  return;
#endif
  // The cursor must not inherit the clip or the group fade from whoever drew
  // last (the home rows leave both on).
  g = gfx_opacidade_grupo;
  gfx_opacidade_grupo = 1.0f;
  gfx_sem_recorte();
  sobre = ponteiro_achar(lista[escreve], nLista[escreve], px, py) >= 0 ? 1.0f : 0.0f;
  d = 26.0f + 6.0f * sobre;
  gfx_cor((GfxRect){ px - d * 0.5f - 3.0f, py - d * 0.5f - 1.0f, d + 6.0f, d + 6.0f },
          0.5f, 0, 0, 0, 0.45f);
  gfx_cor((GfxRect){ px - d * 0.5f, py - d * 0.5f, d, d }, 0.5f, 1, 1, 1, 0.96f);
  d -= 10.0f;
  gfx_cor((GfxRect){ px - d * 0.5f, py - d * 0.5f, d, d }, 0.5f,
          0.10f, 0.11f, 0.13f, 0.30f + 0.5f * sobre);
  gfx_opacidade_grupo = g;
  fecharQuadro();
}
