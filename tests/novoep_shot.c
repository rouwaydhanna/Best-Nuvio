// "New episode" tag on poster cards (novoep.c), with no network: the agenda
// cache is seeded so one followed series aired an episode two days ago.
//   bash tests/novoep_shot.sh /tmp/novoep
#include "dados.h"
#include "text.h"
#include "tex_cache.h"
#include "catalogo.h"
#include "gfx.h"
#include "agenda.h"
#include "novoep.h"
#include "layout.h"
#include <SDL2/SDL_image.h>
#include <GLES2/gl2.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static CatItem itens[4];
static const char *arte[4] = { "deploy/app/art/03.jpg", "deploy/app/art/07.jpg",
                               "deploy/app/art/04.jpg", "deploy/app/art/05.jpg" };

static void quadros(int n) {
  for (int i = 0; i < n; i++) {
    txt_novo_quadro(); gfx_novo_quadro(); tex_novo_quadro(); tex_bombear(3);
    glClearColor(0.06f, 0.06f, 0.07f, 1); glClear(GL_COLOR_BUFFER_BIT);
    for (int c = 0; c < 4; c++) {
      float w = 300, h = 450, x = 120 + c * (w + 28), y = 300;
      GLuint t = tex_obter(arte[c]);
      if (t) gfx_rect((GfxRect){ x, y, w, h }, t, GFX_CARD, 0, 0, 0, 0.04f, 1, 1, 1, 1);
      novoep_desenhar(&itens[c], x, y, w, h, 1.0f);
    }
    SDL_Delay(16);
  }
}
int main(int argc, char **argv) {
  assert(argc >= 2);
  SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER);
  IMG_Init(IMG_INIT_JPG | IMG_INIT_PNG);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
  SDL_Window *w = SDL_CreateWindow("novoep", 0, 0, 1920, 1080, SDL_WINDOW_OPENGL);
  SDL_GLContext gl = SDL_GL_CreateContext(w); assert(gl);
  glViewport(0, 0, 1920, 1080); gfx_tamanho_alvo(1920, 1080); assert(gfx_iniciar());
  dados_iniciar("deploy/app/art"); assert(txt_iniciar("deploy/app", 1)); tex_iniciar(64);
  agenda_iniciar();
  agenda_definir_hoje("2026-12-07");
  for (int i = 0; i < 4; i++) {
    snprintf(itens[i].tipo, sizeof itens[i].tipo, "series");
    snprintf(itens[i].imdb, sizeof itens[i].imdb, "tt000010%d", i);
    itens[i].naLista = 1;
  }
  itens[3].naLista = 0;   // not followed: no tag even with a new episode
  // 0: aired 2 days ago (last episode) -> tag. 1: next episode's day was today -> tag.
  // 2: aired 10 days ago -> no tag. 3: new but not followed -> no tag.
  agenda_registrar("tt0000100", "A", NULL, "Returning Series", 0, 0, NULL, NULL, "2026-12-05");
  agenda_registrar_ult("tt0000100", 2, 6);
  agenda_registrar("tt0000101", "B", NULL, "Returning Series", 1, 3, "Ep", "2026-12-07", "2026-11-30");
  agenda_registrar("tt0000102", "C", NULL, "Returning Series", 0, 0, NULL, NULL, "2026-11-27");
  agenda_registrar_ult("tt0000102", 4, 2);
  agenda_registrar("tt0000103", "D", NULL, "Returning Series", 0, 0, NULL, NULL, "2026-12-06");
  agenda_registrar_ult("tt0000103", 1, 1);
  assert(novoep_tem(&itens[0]) && novoep_tem(&itens[1]));
  assert(!novoep_tem(&itens[2]) && !novoep_tem(&itens[3]));
  quadros(120);
  SDL_Surface *out = SDL_CreateRGBSurfaceWithFormat(0, 1920, 1080, 32, SDL_PIXELFORMAT_RGBA32);
  unsigned char *raw = malloc(1920 * 1080 * 4);
  glReadPixels(0, 0, 1920, 1080, GL_RGBA, GL_UNSIGNED_BYTE, raw);
  for (int y = 0; y < 1080; y++)
    memcpy((char *)out->pixels + y * out->pitch, raw + (1079 - y) * 1920 * 4, 1920 * 4);
  char arq[1024]; snprintf(arq, sizeof arq, "%s.bmp", argv[1]);
  SDL_SaveBMP(out, arq);
  printf("captura: %s\nnovoep: ok\n", arq);
  return 0;
}
