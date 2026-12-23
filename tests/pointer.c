// POINTER (issue #99): hit-test, layers, hover, click = OK, wheel,
// hiding arrow, webOS notices 484/485 and the brake on moving content.
//
//   bash tests/pointer.sh
//
// Compiles only src/pointer.c. The cursor drawing uses gfx_color and the clip,
// which here are fakes: what is tested is the decision (which target, which
// key), not the pixel. The clock and the window are injected so the test does
// not depend on video SDL or on real time.
#include "pointer.h"
#include "gfx.h"
#include <stdio.h>
#include <string.h>

float gfx_opacity_group = 1.0f;
void gfx_no_crop(void) {}
void gfx_color(GfxRect r, float radius, float cr, float cg, float cb, float ca) {
  (void)r; (void)radius; (void)cr; (void)cg; (void)cb; (void)ca;
}

static int failures;
#define CHECK(c, msg) do { if (!(c)) { printf("FAILED: %s (line %d)\n", msg, __LINE__); failures++; } } while (0)

static Uint32 clock_ = 1000;
static Uint32 now(void) { return clock_; }

// Keys the pointer delivered.
static SDL_Event delivered[64];
static int nDelivered;
static void deliver(const SDL_Event *e) { if (nDelivered < 64) delivered[nDelivered++] = *e; }
static void reset(void) { nDelivered = 0; }

static int focusA = -1, focusB = -1, nFocus;
static void focus_on(int a, int b) { focusA = a; focusB = b; nFocus++; }
static int ativA = -1, nEnable;
static void enable(int a, int b) { (void)b; ativA = a; nEnable++; }

static void move(int x, int y) {
  SDL_Event e; SDL_zero(e);
  e.type = SDL_MOUSEMOTION; e.motion.x = x; e.motion.y = y;
  CHECK(pointer_event(&e, deliver) == 1, "movimento e consumido");
}
static void button(Uint32 kind, int x, int y, int b) {
  SDL_Event e; SDL_zero(e);
  e.type = kind; e.button.button = (Uint8)b; e.button.x = x; e.button.y = y;
  CHECK(pointer_event(&e, deliver) == 1, "botao e consumido");
}
static int keycode(Uint32 kind, SDL_Keycode k, int sc) {
  SDL_Event e; SDL_zero(e);
  e.type = kind; e.key.keysym.sym = k; e.key.keysym.scancode = (SDL_Scancode)sc;
  return pointer_event(&e, deliver);
}

// One frame: what `desenhar` registers takes effect for the next events.
static void frame_(void (*draw)(void)) {
  pointer_frame(clock_);
  if (draw) draw();
  pointer_draw();
  clock_ += 16;
}

// Two rows of three cards, 200x100, with a gap of 20. (a, b) = (row, column).
static float scrollY = 0.0f;
static int nRows = 2;
static void home(void) {
  for (int r = 0; r < nRows; r++)
    for (int c = 0; c < 3; c++)
      pointer_target(100 + c * 220.0f, 100 + r * 120.0f - scrollY, 200, 100,
                    focus_on, NULL, r, c);
}
// A sheet on top: a closing backdrop + two items.
static void homeWithSheet(void) {
  home();
  pointer_layer();
  pointer_target(0, 0, 1920, 1080, NULL, enable, 99, 0);
  pointer_target(1400, 0, 520, 1080, NULL, NULL, 0, 0);   // sheet body
  pointer_target(1500, 100, 300, 80, focus_on, NULL, 7, 0);
  pointer_target(1500, 200, 300, 80, focus_on, NULL, 7, 1);
}
static void homeWithModalNoTarget(void) { home(); pointer_layer(); }

int main(void) {
  pointer_test_clock(now);
  pointer_test_window(1920, 1080);
  pointer_start();

  // --- hit-test puro --------------------------------------------------------
  { PointerTarget v[3] = {
      { 0, 0, 100, 100, NULL, NULL, 0, 0 },
      { 50, 50, 100, 100, NULL, NULL, 1, 0 },   // por cima do primeiro
      { 300, 0, 10, 10, NULL, NULL, 2, 0 } };
    CHECK(pointer_find(v, 3, 10, 10) == 0, "so o primeiro contem");
    CHECK(pointer_find(v, 3, 60, 60) == 1, "sobreposicao: o ultimo registrado ganha");
    CHECK(pointer_find(v, 3, 200, 200) == -1, "fora de tudo");
    CHECK(pointer_find(v, 3, 100, 10) == -1, "borda direita e exclusiva");
    CHECK(pointer_find(v, 3, 305, 5) == 2, "alvo pequeno"); }

  // --- zero cost without a pointer ---------------------------------------------
  CHECK(!pointer_active(), "nasce escondido");
  frame_(home);
  reset();
  // Click without ever having moved: the list is empty (nobody registered with
  // the cursor hidden), so the click falls to a plain OK — what the remote's
  // OK would do on the focused item.
  button(SDL_MOUSEBUTTONDOWN, 5, 5, SDL_BUTTON_LEFT);
  button(SDL_MOUSEBUTTONUP, 5, 5, SDL_BUTTON_LEFT);
  CHECK(nDelivered == 2 && delivered[0].type == SDL_KEYDOWN &&
          delivered[0].key.keysym.sym == SDLK_RETURN && delivered[1].type == SDL_KEYUP,
          "click with an empty list = plain OK");
  clock_ += 500;

  // --- hover foca -----------------------------------------------------------
  frame_(home); frame_(home);
  nFocus = 0;
  move(110, 110);                      // fileira 0, coluna 0
  CHECK(focusA == 0 && focusB == 0 && nFocus == 1, "hover foca o card sob o cursor");
  move(120, 115);
  CHECK(nFocus == 1, "moving inside the same target doesn't refocus");
  frame_(home);
  clock_ += 200;
  move(560, 110);                      // coluna 2
  CHECK(focusA == 0 && focusB == 2, "hover troca de coluna");
  move(310, 95);                       // in the gap between the rows? (y<100) nothing
  CHECK(focusB == 2, "gap doesn't unfocus");

  // --- moving content does not drag the hover ------------------------------
  // Three rows. Focus row 1; the "page" scrolls 120 up (as the home does when
  // focusing a row) and row 2 rises under the stationary cursor. The hand's
  // next tremor must NOT focus it — otherwise the page scrolls down by
  // itself. Once settled, moving again focuses, because then it is the user.
  nRows = 3;
  frame_(home); frame_(home);
  clock_ += 200;
  move(110, 230);
  CHECK(focusA == 1 && focusB == 0, "hover on row 1");
  scrollY = 60.0f;  frame_(home);      // rolando
  scrollY = 120.0f; frame_(home);      // row 2 is under the cursor
  move(111, 231);
  CHECK(focusA == 1, "while scrolling the hover doesn't change rows");
  frame_(home); clock_ += 200; frame_(home);   // assentou
  move(112, 232);
  CHECK(focusA == 2, "settled, the next movement focuses what is under the cursor");
  nRows = 2;
  scrollY = 0.0f; frame_(home); clock_ += 300; frame_(home); frame_(home);

  // --- click = focus + OK, long press leaves the duration -----------------------
  reset(); nFocus = 0;
  clock_ += 300;
  move(340, 230);                      // fileira 1, coluna 1
  button(SDL_MOUSEBUTTONDOWN, 340, 230, SDL_BUTTON_LEFT);
  CHECK(focusA == 1 && focusB == 1, "click focuses before the OK");
  CHECK(nDelivered == 1 && delivered[0].type == SDL_KEYDOWN &&
          delivered[0].key.keysym.sym == SDLK_RETURN, "botao desce = KEYDOWN RETURN");
  clock_ += 800;
  button(SDL_MOUSEBUTTONUP, 340, 230, SDL_BUTTON_LEFT);
  CHECK(nDelivered == 2 && delivered[1].type == SDL_KEYUP &&
          delivered[1].key.keysym.sym == SDLK_RETURN, "botao sobe = KEYUP RETURN (duracao = segurar)");

  // A click on the emptiness of a screen WITH targets triggers nothing.
  frame_(home); reset();
  clock_ += 300;
  button(SDL_MOUSEBUTTONDOWN, 1800, 900, SDL_BUTTON_LEFT);
  button(SDL_MOUSEBUTTONUP, 1800, 900, SDL_BUTTON_LEFT);
  CHECK(nDelivered == 0, "click on empty space isn't OK");

  // --- dedupe: a key OK stuck to the click counts once ---------------------
  frame_(home); reset();
  clock_ += 300;
  button(SDL_MOUSEBUTTONDOWN, 110, 110, SDL_BUTTON_LEFT);
  CHECK(keycode(SDL_KEYDOWN, SDLK_RETURN, 0) == 1, "RETURN logo apos o clique e engolido");
  button(SDL_MOUSEBUTTONUP, 110, 110, SDL_BUTTON_LEFT);
  CHECK(keycode(SDL_KEYUP, SDLK_RETURN, 0) == 1, "o KEYUP dele tambem");
  CHECK(nDelivered == 2, "so o par do clique chegou");
  clock_ += 300; reset();
  CHECK(keycode(SDL_KEYDOWN, SDLK_RETURN, 0) == 0, "RETURN sozinho passa");
  clock_ += 20;
  button(SDL_MOUSEBUTTONDOWN, 110, 110, SDL_BUTTON_LEFT);
  button(SDL_MOUSEBUTTONUP, 110, 110, SDL_BUTTON_LEFT);
  CHECK(nDelivered == 0, "clique colado num RETURN de tecla e engolido");
  CHECK(keycode(SDL_KEYUP, SDLK_RETURN, 0) == 0, "KEYUP do RETURN de tecla passa");

  // --- camada: folha por cima ----------------------------------------------
  clock_ += 300;
  frame_(homeWithSheet); frame_(homeWithSheet);
  clock_ += 200;                       // the focused card disappeared: a short brake
  nFocus = 0;
  move(110, 110);
  CHECK(nFocus == 0, "home card under the sheet doesn't focus");
  move(1600, 120);
  CHECK(focusA == 7 && focusB == 0, "sheet item focuses");
  reset(); nEnable = 0;
  clock_ += 300;
  button(SDL_MOUSEBUTTONDOWN, 400, 700, SDL_BUTTON_LEFT);
  CHECK(nEnable == 0, "ativar espera o botao subir");
  button(SDL_MOUSEBUTTONUP, 400, 700, SDL_BUTTON_LEFT);
  CHECK(nEnable == 1 && ativA == 99 && nDelivered == 0,
          "sheet background: own activation, no OK");
  clock_ += 300;
  button(SDL_MOUSEBUTTONDOWN, 1600, 900, SDL_BUTTON_LEFT);
  button(SDL_MOUSEBUTTONUP, 1600, 900, SDL_BUTTON_LEFT);
  CHECK(nEnable == 1 && nDelivered == 0, "empty sheet body: shield, nothing");

  // A modal that registers nothing: the click becomes a plain OK, so nobody gets stuck.
  clock_ += 300;
  frame_(homeWithModalNoTarget); frame_(homeWithModalNoTarget);
  reset();
  move(110, 110);
  button(SDL_MOUSEBUTTONDOWN, 110, 110, SDL_BUTTON_LEFT);
  button(SDL_MOUSEBUTTONUP, 110, 110, SDL_BUTTON_LEFT);
  CHECK(nDelivered == 2 && delivered[0].key.keysym.sym == SDLK_RETURN,
          "modal without a target: click = OK");

  // --- wheel becomes an arrow, with a brake ---------------------------------------
  reset();
  clock_ += 300;
  { SDL_Event e; SDL_zero(e);
    e.type = SDL_MOUSEWHEEL; e.wheel.y = -1;
    pointer_event(&e, deliver);
    pointer_event(&e, deliver);          // mesmo instante: freado
    CHECK(nDelivered == 2 && delivered[0].key.keysym.sym == SDLK_DOWN,
            "wheel down = one arrow down");
    clock_ += 100;
    e.wheel.y = 1; pointer_event(&e, deliver);
    CHECK(nDelivered == 4 && delivered[2].key.keysym.sym == SDLK_UP, "wheel up");
    clock_ += 100;
    e.wheel.y = 0; e.wheel.x = 1; pointer_event(&e, deliver);
    CHECK(nDelivered == 6 && delivered[4].key.keysym.sym == SDLK_RIGHT, "rodinha lateral"); }
  CHECK(pointer_active(), "wheel doesn't hide the cursor");

  // --- arrow hides; 484/485 belong to the pointer ------------------------------
  CHECK(keycode(SDL_KEYDOWN, SDLK_DOWN, 0) == 0, "the arrow goes on to the screen");
  CHECK(!pointer_active(), "seta esconde o cursor");
  frame_(home);
  reset();
  CHECK(keycode(SDL_KEYDOWN, 0, 484) == 1, "484 (cursor mostrou) e consumido");
  CHECK(pointer_active(), "484 mostra");
  CHECK(keycode(SDL_KEYUP, 0, 484) == 1, "KEYUP do 484 tambem");
  CHECK(keycode(SDL_KEYDOWN, 0, 485) == 1, "485 (cursor escondeu) e consumido");
  CHECK(!pointer_active(), "485 esconde");
  CHECK(nDelivered == 0, "no notice becomes a key");

  // --- dorme parado --------------------------------------------------------
  move(110, 110);
  CHECK(pointer_active(), "movimento acorda");
  clock_ += 5000;
  frame_(home);
#ifdef __APPLE__
  CHECK(!pointer_active(), "parado 5 s, dorme");
#else   // the TV's own system puts the cursor to sleep and says so with 485
  CHECK(pointer_active(), "on the TV only the 485 hides it");
#endif

  // --- conversao janela -> logico -----------------------------------------
  pointer_test_window(960, 540);
  move(480, 270);
  CHECK(pointer_x() > 959 && pointer_x() < 961 && pointer_y() > 539 && pointer_y() < 541,
          "janela de metade: coordenada dobra");

  // --- botao direito = Voltar (Mac) ---------------------------------------
  reset();
  button(SDL_MOUSEBUTTONDOWN, 10, 10, SDL_BUTTON_RIGHT);
  button(SDL_MOUSEBUTTONUP, 10, 10, SDL_BUTTON_RIGHT);
  CHECK(nDelivered == 2 && delivered[0].key.keysym.sym == SDLK_AC_BACK, "direito = Voltar");

  if (failures) { printf("%d failure(s)\n", failures); return 1; }
  printf("ponteiro: ok\n");
  return 0;
}
