// CAPTURE OF THE UPDATE CARD, in the four states that matter.
//
// It exists because this card is the only one in the interface that CANNOT BE PHOTOGRAPHED
// using the app: it only opens when there is a newer version on GitHub than the
// installed one, and the branch with buttons and bar only exists where the Homebrew Channel is.
// Photographing for real would require holding a release, a rooted TV and the
// right moment all at once — that is why the image 20-update.png was
// missing from the second post's album for two days.
//
// It includes src/atualizacao.c: tagNova, notas, estado and the bar are static, and
// seeding from inside is the only way to stage the four cases without a network.
#include "../src/atualizacao.c"
#include "gfx.h"
#include "text.h"
#include "tex_cache.h"
#include "ajustes.h"
#include <SDL2/SDL_image.h>
#include <assert.h>

// THE FLOOR MATTERS, and this has already cost two polishing rounds in this codebase: the
// card lives ON TOP OF THE HOME, and a harness that clears the screen to black validates a
// drawing that on the TV appears over art. Here the home is not assembled, so the
// most honest thing that can be done is the background art with the same veil
// that the home uses behind a modal card.
static void chaoDeHome(GLuint arte) {
  if (arte) {
    gfx_tex_aspect_atual = 0.0f;
    gfx_rect((GfxRect){ 0, 0, NV_TELA_W, NV_TELA_H }, arte, GFX_FUNDO,
             0.0f, 0, 0, 0.0f, 1, 1, 1, 1);
  }
}

// Size of the captured frame. 1920x1080 is the LG's; 1280x720 is that of the TVs
// that draw at 720p (older Tizen, LG 2015), where the layout is the same but the
// clip (glScissor) is converted to buffer pixels — and where a scale error
// would cut the notes in the wrong place.
static int capW = 1920, capH = 1080;

static void captura(const char *nome, SDL_Window *win, GLuint arte) {
  int i;
  for (i = 0; i < 90; i++) {
    SDL_PumpEvents();
    txt_novo_quadro();
    tex_novo_quadro();
    tex_bombear(6);
    gfx_novo_quadro();
    glClearColor(0.051f, 0.051f, 0.051f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    chaoDeHome(arte);
    atualizacao_atualizar(1.0f / 60.0f, SDL_GetTicks());
    atualizacao_desenhar(SDL_GetTicks());
    if (i == 89) {
      unsigned char *pix = malloc((size_t)capW * capH * 4);
      SDL_Surface *s;
      int y;
      assert(pix);
      glReadPixels(0, 0, capW, capH, GL_RGBA, GL_UNSIGNED_BYTE, pix);
      s = SDL_CreateRGBSurfaceWithFormat(0, capW, capH, 32,
                                         SDL_PIXELFORMAT_RGBA32);
      assert(s);
      for (y = 0; y < capH; y++)
        memcpy((char *)s->pixels + y * s->pitch,
               pix + (size_t)(capH - 1 - y) * capW * 4, (size_t)capW * 4);
      assert(SDL_SaveBMP(s, nome) == 0);
      SDL_FreeSurface(s);
      free(pix);
    }
    SDL_GL_SwapWindow(win);
  }
  printf("captura: %s\n", nome);
}

// The notes come from the GitHub release in Markdown and go through limparNotas before
// reaching the screen. Seeding the RAW MARKDOWN, and not the already-cleaned text, is what makes
// the capture also prove the section cutter and the markup cutter.
static const char MD[] =
  "## Added\n"
  "- Schedule screen: every show you follow on a time axis, with reminders\n"
  "- Lists in the Library: Trakt, Simkl and your Nuvio collections\n"
  "- Audience charts and famous quotes on a title's page\n"
  "\n"
  "## Fixed\n"
  "- Focus is filled, never outlined, across the whole interface\n"
  "- Channel logos no longer draw a black box around the mark\n"
  "\n"
  "## Notes\n"
  "Install with the Homebrew Channel or Developer Mode.\n";

// The notes as really published, read from the catalog. The capture follows
// the next long release without keeping an old copy of the text in this harness.
static char mdLongo[16384];
static void lerNotasLongas(void) {
  FILE *f = fopen("lab-catalog/releases/latest.json", "rb");
  char json[24576];
  size_t n;
  assert(f);
  n = fread(json, 1, sizeof json - 1, f);
  json[n] = 0;
  fclose(f);
  assert(textoJson(json, "body", mdLongo, sizeof mdLongo));
  assert(strstr(mdLongo, "## Fontes e plugins") != NULL);
}

static void tecla(SDL_Keycode k) {
  SDL_Event e;
  memset(&e, 0, sizeof e);
  e.type = SDL_KEYDOWN;
  e.key.keysym.sym = k;
  atualizacao_evento(&e);
}

static void semearMd(const char *md, int comoEstado, float pct, const char *passo) {
  snprintf(tagNova, sizeof tagNova, "%s", "1.2.0");
  limparNotas(md, notas, sizeof notas);
  snprintf(ipkUrl, sizeof ipkUrl, "%s",
           "https://github.com/alenkpedro/better-nuvio/releases/download/"
           "v1.2.0/space.nuvio.native.legacy_1.2.0_arm.ipk");
  estado = comoEstado;
  instPct = pct;
  snprintf(instPasso, sizeof instPasso, "%s", passo ? passo : "");
  aberto = 1; mostrado = 1; entrada = 1.0f;
  reiniciarVista();
}
static void semear(int comoEstado, float pct, const char *passo) {
  semearMd(MD, comoEstado, pct, passo);
}

// LONG NOTES: the footer must not move and the scroll must reach the
// end. `sufixo` tells 1080p from 720p.
static void longas(SDL_Window *w, GLuint arte, const char *saida, const char *sufixo) {
  char nome[600];
  int i;
  float max;
  semearMd(mdLongo, AT_PARADO, 0.0f, "");
  snprintf(nome, sizeof nome, "%s-longo-topo%s.bmp", saida, sufixo);
  captura(nome, w, arte);
  max = rolarMax();
  // Focus starts on the primary, the notes window ends before the footer and the
  // 1.4.5 text does not fit in it (otherwise this case would prove nothing).
  assert(foco == 0);
  assert(max > 0.0f);
  assert(AT_Y + AT_H - AT_RODAPE_H <= AT_Y + AT_H - 96.0f);
  for (i = 0; i < 40; i++) tecla(SDLK_DOWN);
  assert(rolarAlvo == max);
  assert(foco == 0);            // scrolling does not move the buttons' focus
  snprintf(nome, sizeof nome, "%s-longo-fim%s.bmp", saida, sufixo);
  captura(nome, w, arte);
  // Reached the end (the drawing re-clamps with the frame's vistaH, hence the slack).
  assert(rolar > max - 1.0f && rolar <= max + 1.0f);
  // NO INSTALLER (the Tizen case): same fixed footer, with the address.
  semearMd(mdLongo, AT_PARADO, 0.0f, "");
  ipkUrl[0] = 0;
  snprintf(nome, sizeof nome, "%s-longo-tizen%s.bmp", saida, sufixo);
  captura(nome, w, arte);
  for (i = 0; i < 3; i++) tecla(SDLK_UP);
  assert(rolarAlvo == 0.0f);
}

int main(int argc, char **argv) {
  const char *saida = argc > 1 ? argv[1] : "/tmp/nuvio-update";
  char nome[600];
  SDL_Window *w;
  SDL_GLContext gl;
  GLuint arte;

  assert(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) == 0);
  IMG_Init(IMG_INIT_PNG | IMG_INIT_JPG);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
#ifndef __APPLE__  /* NV_GL_ES_LINUX: on Linux the app draws with GLES2, like the TV */
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
#endif
  w = SDL_CreateWindow("Nuvio: cartao de atualizacao", SDL_WINDOWPOS_CENTERED,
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
  tex_iniciar(64);
  gfx_icones_dir("deploy/app/art");
  mtx = SDL_CreateMutex();

  arte = tex_obter("deploy/app/art/00.jpg");
  { int i; for (i = 0; i < 40 && !arte; i++) { tex_bombear(6);
      arte = tex_obter("deploy/app/art/00.jpg"); SDL_Delay(16); } }

  semear(AT_PARADO, 0.0f, "");
  snprintf(nome, sizeof nome, "%s-aviso.bmp", saida);
  captura(nome, w, arte);

  foco = 1;   // "Depois"
  snprintf(nome, sizeof nome, "%s-depois.bmp", saida);
  captura(nome, w, arte);

  semear(AT_INSTALANDO, 62.0f, "Downloading");
  snprintf(nome, sizeof nome, "%s-baixando.bmp", saida);
  captura(nome, w, arte);

  semear(AT_PRONTO, 100.0f, "");
  snprintf(nome, sizeof nome, "%s-pronto.bmp", saida);
  captura(nome, w, arte);

  lerNotasLongas();
  longas(w, arte, saida, "");
  capW = 1280; capH = 720;
  SDL_SetWindowSize(w, capW, capH);
  glViewport(0, 0, capW, capH);
  gfx_tamanho_alvo(capW, capH);
  longas(w, arte, saida, "-720p");

  tex_encerrar();
  txt_encerrar();
  gfx_encerrar();
  SDL_GL_DeleteContext(gl);
  SDL_DestroyWindow(w);
  SDL_Quit();
  puts("PASS: capturas do cartao de atualizacao gravadas.");
  return 0;
}
