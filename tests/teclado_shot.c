// CAPTURES OF THE KEYBOARD MODAL, in the four alphabets the app opens.
//
// It exists because of #88: the Xtream username/password alphabet has 73
// symbols, the 6-column grid asked for 13 rows, the ceiling was 8 and the digits
// ended up OUTSIDE the grid — neither drawn nor reachable. The owner photographed
// the keyboard cut off after "P". Here the test does not just photograph: it
// sweeps the grid with the D-pad and checks that EACH of the 73 symbols was
// typed, because "shows on the screen" and "can be pressed" are two different
// claims. On the old grid the sweep stops at 'Q' (index 42 = 7 rows x 6 columns).
//
// The alphabets are COPIED from ajustes.c (there they are static). If they ever
// change there, this test remains valid for the format; what it measures is the
// grid.
#include "teclado.h"
#include "dados.h"
#include "ajustes.h"
#include "gfx.h"
#include "text.h"
#include "tex_cache.h"
#include <SDL2/SDL.h>
#include <SDL2/SDL_image.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *XT =
  "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-@!#$%&*+=";
static const char *PORTAL = "abcdefghijklmnopqrstuvwxyz0123456789.:-";
static const char *MAC = "0123456789abcdef:";

static SDL_Window *janela;

static void tecla(SDL_Keycode k) {
  SDL_Event e;
  memset(&e, 0, sizeof e);
  e.type = SDL_KEYDOWN;
  e.key.keysym.sym = k;
  teclado_evento(&e);
}
static void teclas(SDL_Keycode k, int n) { while (n-- > 0) tecla(k); }

static void quadro(void) {
  SDL_PumpEvents();
  txt_novo_quadro();
  tex_novo_quadro();
  tex_bombear(12);
  gfx_novo_quadro();
  teclado_atualizar(1.0f / 60.0f, SDL_GetTicks());
  glClearColor(0.051f, 0.051f, 0.051f, 1.0f);
  glClear(GL_COLOR_BUFFER_BIT);
  teclado_desenhar(SDL_GetTicks());
  SDL_GL_SwapWindow(janela);
}

static void captura(const char *saida, const char *sufixo) {
  unsigned char *pix = malloc(1920 * 1080 * 4);
  SDL_Surface *s;
  char nome[600];
  int i, y;
  assert(pix);
  for (i = 0; i < 45; i++) quadro();
  glReadPixels(0, 0, 1920, 1080, GL_RGBA, GL_UNSIGNED_BYTE, pix);
  s = SDL_CreateRGBSurfaceWithFormat(0, 1920, 1080, 32, SDL_PIXELFORMAT_RGBA32);
  assert(s);
  for (y = 0; y < 1080; y++)
    memcpy((char *)s->pixels + y * s->pitch, pix + (1079 - y) * 1920 * 4,
           1920 * 4);
  snprintf(nome, sizeof nome, "%s-%s.bmp", saida, sufixo);
  assert(SDL_SaveBMP(s, nome) == 0);
  SDL_FreeSurface(s);
  free(pix);
  printf("captura: %s\n", nome);
}

// Closes without residual animation: the next opening starts from zero.
static void fechar(void) {
  int i;
  tecla(SDLK_ESCAPE);
  for (i = 0; i < 60; i++) quadro();
  (void)teclado_resultado();
}

int main(int argc, char **argv) {
  const char *saida = argc > 1 ? argv[1] : "/tmp/nuvio-teclado";
  const char *dir = getenv("NUVIO_DADOS");
  SDL_GLContext gl;
  int falhou = 0;
  if (!dir || !*dir) return 2;
  assert(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) == 0);
  IMG_Init(IMG_INIT_PNG | IMG_INIT_JPG);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
#ifndef __APPLE__  /* NV_GL_ES_LINUX: on Linux the app draws with GLES2, like the TV */
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
#endif
  janela = SDL_CreateWindow("Nuvio: revisao do teclado", SDL_WINDOWPOS_CENTERED,
                           SDL_WINDOWPOS_CENTERED, 1920, 1080,
                           SDL_WINDOW_OPENGL | SDL_WINDOW_SHOWN);
  assert(janela);
  gl = SDL_GL_CreateContext(janela);
  assert(gl);
  SDL_GL_SetSwapInterval(0);
  glViewport(0, 0, 1920, 1080);
  gfx_tamanho_alvo(1920, 1080);
  assert(gfx_iniciar());
  assert(txt_iniciar("deploy/app", 1));
  tex_iniciar(96);
  gfx_icones_dir("deploy/app/art");
  dados_iniciar(dir);
  ajustes_iniciar();

  // 1. PROOF OF REACH, without assuming the grid geometry: for each row f,
  // reopens the modal, goes down f times, hugs the left, and presses OK on each
  // column up to the right edge, noting every symbol that entered the text.
  // Reopening per row is what keeps the text below the ceiling (64 < 73) and the
  // focus away from "pronto". Going down past the end is on purpose: the focus
  // has to stop at the delete/clear/done row, which types nothing.
  { int f, c, k;
    char visto[256] = { 0 };
    const char *p;
    for (f = 0; f < 20; f++) {
      teclado_abrir_com("Usuário Xtream", "", 64, XT, NULL);
      teclas(SDLK_DOWN, f);
      teclas(SDLK_LEFT, 30);
      for (c = 0; c < 30; c++) {
        int antes = (int)strlen(teclado_texto());
        tecla(SDLK_RETURN);
        k = (int)strlen(teclado_texto());
        if (k > antes) visto[(unsigned char)teclado_texto()[k - 1]] = 1;
        tecla(SDLK_RIGHT);
      }
      fechar();
    }
    for (p = XT; *p; p++)
      if (!visto[(unsigned char)*p]) {
        printf("FALHA: simbolo '%c' inalcancavel no teclado Xtream\n", *p);
        falhou = 1;
      }
    // Without leaving early: the captures serve precisely to see the failure.
    if (!falhou) puts("ok: os 73 simbolos do teclado Xtream sao alcancaveis");
  }

  teclado_abrir_com("Usuário Xtream", "Como o provedor mandou", 48, XT, "joao2024");
  teclas(SDLK_DOWN, 4);          // focus on the digits row
  teclas(SDLK_RIGHT, 3);
  captura(saida, "xtream");
  fechar();

  // 2. The short ones: the 6-column layout MUST NOT change.
  teclado_abrir_com("Portal Stalker (MAC)", "Endereço e porta, sem http://", 48,
                    PORTAL, "meu-portal.tv:8080");
  captura(saida, "portal");
  fechar();
  teclado_abrir_com("MAC do portal", "Formato 00:1a:79:xx:xx:xx", 17, MAC, NULL);
  captura(saida, "mac");
  fechar();
  teclado_abrir("Código do amigo", "Peça o código que aparece na tela dele", 6);
  captura(saida, "padrao");
  fechar();
  if (falhou) { puts("FAIL: capturas gravadas, mas ha simbolo inalcancavel."); return 1; }
  puts("PASS: capturas do teclado gravadas.");
  return 0;
}
