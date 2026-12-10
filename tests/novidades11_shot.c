// CAPTURES OF THE 1.1 WHAT'S NEW CARD, no interaction and no network.
//
// It exists for the reason tests/agenda_shot.c and tests/social_shot.c already
// record: TV interface judged by code alone comes out unreadable at 3 m. And here
// there is an aggravating factor — there are SEVEN figures hand-drawn with gfx_*, and each
// one can have this repository's classic defect without the compiler saying anything:
// the gfx_cor radius is a FRACTION OF THE SHORTER SIDE (in a tall rectangle, the WIDTH), and
// light text on a light surface disappears.
//
// What each photo proves:
//   -pt-0 .. -pt-6   the seven pages in Portuguese, with the whole figure inside the
//                    card and the four feature lines not overflowing;
//   -en-0 .. -en-6   the same in English. The translation table may not have the new
//                    keys yet (they are delivered separately, in
//                    i18n-novidades11.txt); to see the real English before the
//                    merge, compile with a draft idioma_tab.h ahead of
//                    -Isrc, which is what the .sh does when the NUVIO_TAB
//                    file exists;
//   -reduzido        page 1 with "reduzir animacoes": the alarm clock does not
//                    shake and the page changes DRY — no slide and no half
//                    transparency. The reminder state on the thumbnail MUST NOT
//                    depend on animating.
//
// NUVIO_DADOS points to a temporary folder and the .c ABORTS if dados_dir() is not
// exactly it: closing the card WRITES novidades-11.txt, and a test in this
// repository has already overwritten the owner's real data.
#include "novidades11.h"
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

// Settings saved to disk and read by ajustes_dir: it is the public path
// to choose the language and "reduzir animacoes" without a test setter. The keys are the
// same as in ajustes.txt on the device.
static void ajustesDeTeste(int idiomaIngles, int animReduzidas) {
  char caminho[600];
  FILE *f;
  snprintf(caminho, sizeof caminho, "%s/ajustes.txt", dados_dir());
  f = fopen(caminho, "w");
  if (!f) return;
  fprintf(f, "idioma %d\nanimacoes %d\n", idiomaIngles, animReduzidas);
  fclose(f);
  ajustes_dir(dados_dir());
}

static void captura(const char *nome, SDL_Window *win) {
  int i;
  for (i = 0; i < 60; i++) {
    SDL_PumpEvents();
    txt_novo_quadro();
    tex_novo_quadro();
    tex_bombear(32);
    gfx_novo_quadro();
    novidades11_atualizar(1.0f / 60.0f, SDL_GetTicks());
    glClearColor(0.051f, 0.051f, 0.051f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    novidades11_desenhar(SDL_GetTicks());
    if (i == 59) {
      unsigned char *pix = malloc(1920 * 1080 * 4);
      SDL_Surface *s;
      int y;
      assert(pix);
      glReadPixels(0, 0, 1920, 1080, GL_RGBA, GL_UNSIGNED_BYTE, pix);
      s = SDL_CreateRGBSurfaceWithFormat(0, 1920, 1080, 32,
                                         SDL_PIXELFORMAT_RGBA32);
      assert(s);
      for (y = 0; y < 1080; y++)
        memcpy((char *)s->pixels + y * s->pitch, pix + (1079 - y) * 1920 * 4,
               1920 * 4);
      assert(SDL_SaveBMP(s, nome) == 0);
      SDL_FreeSurface(s);
      free(pix);
    }
    SDL_GL_SwapWindow(win);
  }
  printf("captura: %s\n", nome);
}

int main(int argc, char **argv) {
  const char *saida = argc > 1 ? argv[1] : "/tmp/nuvio-novidades11";
  char nome[600];
  SDL_Window *w;
  SDL_GLContext gl;
  int p;

  assert(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) == 0);
  IMG_Init(IMG_INIT_PNG | IMG_INIT_JPG);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
#ifndef __APPLE__  /* NV_GL_ES_LINUX: on Linux the app draws with GLES2, like the TV */
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
#endif
  w = SDL_CreateWindow("Nuvio: revisao do cartao da 1.1", SDL_WINDOWPOS_CENTERED,
                       SDL_WINDOWPOS_CENTERED, 1920, 1080,
                       SDL_WINDOW_OPENGL | SDL_WINDOW_SHOWN);
  assert(w);
  gl = SDL_GL_CreateContext(w);
  assert(gl);
  SDL_GL_SetSwapInterval(0);
  glViewport(0, 0, 1920, 1080);
  gfx_tamanho_alvo(1920, 1080);
  assert(gfx_iniciar());
  assert(txt_iniciar("deploy/app", 1));
  tex_iniciar(160);
  gfx_icones_dir("deploy/app/art");

  dados_iniciar(".");
  { const char *esperado = getenv("NUVIO_DADOS");
    if (!esperado || !esperado[0] || strcmp(dados_dir(), esperado)) {
      printf("FALHA: dados_dir() e [%s], esperado [%s]. Rode por "
             "tests/novidades11_shot.sh.\n",
             dados_dir(), esperado ? esperado : "(vazia)");
      return 1;
    } }

  // --- PORTUGUES: as sete paginas ------------------------------------------
  ajustesDeTeste(0, 0);
  for (p = 0; p < 7; p++) {
    novidades11_abrir(p);
    snprintf(nome, sizeof nome, "%s-pt-%d.bmp", saida, p);
    captura(nome, w);
  }

  // --- INGLES: as mesmas sete ----------------------------------------------
  ajustesDeTeste(1, 0);
  for (p = 0; p < 7; p++) {
    novidades11_abrir(p);
    snprintf(nome, sizeof nome, "%s-en-%d.bmp", saida, p);
    captura(nome, w);
  }

  // --- REDUCE ANIMATIONS ----------------------------------------------------
  // Page 1 after ONE page change: with the setting on, the content
  // has to be in place and OPAQUE already in the first frame. Without it the capture
  // would come out shifted 44 px and at 30% alpha — which is exactly what this
  // setting exists to avoid.
  ajustesDeTeste(0, 1);
  novidades11_abrir(0);
  { SDL_Event e;
    memset(&e, 0, sizeof e);
    e.type = SDL_KEYDOWN;
    e.key.keysym.sym = SDLK_RIGHT;
    novidades11_evento(&e);
    novidades11_evento(&e);
    e.key.keysym.sym = SDLK_LEFT;
    novidades11_evento(&e);
    novidades11_evento(&e); }
  snprintf(nome, sizeof nome, "%s-reduzido.bmp", saida);
  captura(nome, w);

  // THE CARD CLOSES AND WRITES, and the mark has to be the NEW one and not the Guide's: the
  // TV Guide card is still decided by its own file, and
  // overwriting it would make this version erase that announcement for anyone who never
  // saw it. This is a check, not a photo — but it lives here because it is the only time
  // this module writes anything.
  { SDL_Event e;
    char *marca;
    memset(&e, 0, sizeof e);
    e.type = SDL_KEYDOWN;
    e.key.keysym.sym = SDLK_AC_BACK;
    novidades11_evento(&e);
    assert(!novidades11_aberto());
    marca = dados_ler("novidades-11.txt");
    assert(marca);
    free(marca);
    marca = dados_ler("novidades-guia.txt");
    if (marca) { printf("FALHA: o cartao da 1.1 escreveu na marca do Guia.\n");
                 return 1; }
    printf("marca gravada: novidades-11.txt (e so ela)\n"); }

  tex_encerrar();
  txt_encerrar();
  gfx_encerrar();
  SDL_GL_DeleteContext(gl);
  SDL_DestroyWindow(w);
  SDL_Quit();
  puts("PASS: capturas do cartao da 1.1 gravadas.");
  return 0;
}
