// CAPTURE OF THE QUOTES AND PRODUCTION-SHEET PANELS, without network.
//
// Same reason as tests/series_audio_shot.c: a long-text panel on a TV is judged by
// eye, not by assertion. What is under the eye here is (a) whether the focus
// surface follows the height of the line instead of having a fixed height, (b)
// whether the SELECTED line reads as selected in this base's vocabulary —
// filled light surface, dark text, no outline — (c) whether the quote-mark
// column holds the vertical alignment of lines of 1, 2 and 3 rows, and (d)
// whether the source credit fits.
//
// THE LINES HERE ARE NEUTRAL MEASUREMENT TEXT, and this is ON PURPOSE — it is
// not laziness about copying the source. Two reasons, both practical:
//
//   1. The capture exists to judge FORM, and a famous line is the worst possible
//      material for that: whoever looks reads the line, recognizes the film and
//      stops seeing the typography. Text that says nothing returns the eye to
//      the line break, the leading and the column, which is what is under
//      judgment.
//   2. The length here is CHOSEN to hit the limits of the drawing — one line,
//      two, three, and one that overflows the three and has to end with "…".
//      A real line falls where it falls, and does not cover the four cases.
//
// The REAL data path is still covered, and by a real test:
// tests/series_quotes.c uses a Wikidata response and Wikiquote wikitext copied
// byte by byte from the wire. This capture is not about data, it is about
// drawing.
//
// IT DOES NOT CALL data_start ON PURPOSE: without it nothing is read or written.
#include "series_quotes.h"
#include "gfx.h"
#include "text.h"
#include "tex_cache.h"
#include "layout.h"
#include <SDL2/SDL.h>
#include <SDL2/SDL_image.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/series_quotes.c"

typedef struct { const char *who, *text; } Fx;

// THE FIVE SHAPES THE DRAWING NEEDS TO HANDLE, one per line, in the order in
// which they appear in the capture. The speaker's NAME is generic for the same
// reason as the text: "Personagem A" does not distract, and what matters about
// it is the length.
//
//   0  three full lines           -> the focus surface must be three
//                                    lines tall, not a fixed height
//   1  one short line             -> the surface shrinks with it; it is the case
//                                    where a fixed height would show at once
//   2  two lines WITHOUT SPEAKER  -> the attribution disappears and leaves no
//                                    hole nor pushes the next quote
//   3  overflows the three lines  -> must end with "…" instead of stopping
//                                    in the middle of a word
//   4  two lines with quotes INSIDE -> a Wikiquote line often already carries
//                                    dialogue quotes in the middle; the big
//                                    quote-mark column MUST NOT dance because
//                                    of that
static const Fx LINES[] = {
  { "Personagem A",
    "Esta primeira fala de medida e comprida o bastante para ocupar tres "
    "linhas inteiras da coluna, e existe para mostrar que a superficie de foco "
    "cresce junto com o texto em vez de ter uma altura combinada de antemao." },
  { "Personagem B", "Uma fala curta de uma linha so." },
  { "",
    "Esta fala nao tem nome de quem falou, que e o caso de perto de metade do "
    "que vem do Wikiquote, e por isso ela termina no fim do texto." },
  { "Personagem C com nome comprido",
    "Esta ultima fala de medida passa das tres linhas de proposito, e enche "
    "muito mais coluna do que cabe, para que o corte apareca na captura: o que "
    "se quer ver aqui e a reticencia fechando a terceira linha no fim de uma "
    "palavra inteira, e nunca no meio de uma, porque quem le precisa saber que "
    "o que falta foi o aplicativo que aparou." },
  { "Personagem D",
    "Uma fala de medida com \"aspas de dialogo\" dentro dela, para conferir "
    "que a coluna da aspa grande continua no mesmo lugar." }
};
// The sheet comes with the labels already in Portuguese because that is how
// addFact receives them from the module (it goes through i18n first). The values
// are invented and round; what matters here is the LENGTH of the awards list,
// which is the field that wraps the most in the narrow panel.
static const Fx SHEET[] = {
  { "Budget", "US$ 185 mi" },
  { "Box office", "US$ 1.01 bi" },
  { "Filmed in", "Cidade Um · Estúdio Dois (estúdios) · Cidade Três · Cidade Quatro" },
  { "Based on", "Obra de exemplo" },
  { "Awards", "Prêmio de exemplo de melhor ator secundário · Prêmio de exemplo de melhor edição de som · Prêmio de exemplo de melhor vilão" }
};

static void load(const Fx *q, int nq, const Fx *f, int nf,
                     const char *page, int pt, int sel) {
  int i;
  nPhrases = nFacts = 0;
  for (i = 0; i < nq && i < SF_PHRASE_MAX; i++) {
    snprintf(phrases[i].who, SF_WHO, "%s", q[i].who);
    snprintf(phrases[i].text, SF_TEXT, "%s", q[i].text);
    nPhrases++;
  }
  // Goes through the real addFact: it is what decides where a long list is cut,
  // and the capture exists precisely to look at that cut.
  for (i = 0; i < nf; i++) {
    char v[300];
    snprintf(v, sizeof v, "%s", f[i].text);
    firstItems(v, 3);
    addFact(f[i].who, v);
  }
  snprintf(pageWq, sizeof pageWq, "%s", page);
  emPortuguese = pt;
  selected = sel;
}

static void write_out(const char *name_str, SDL_Window *win) {
  unsigned char *pix = (unsigned char *)malloc(1920 * 1080 * 4);
  SDL_Surface *s;
  int y;
  assert(pix);
  glReadPixels(0, 0, 1920, 1080, GL_RGBA, GL_UNSIGNED_BYTE, pix);
  s = SDL_CreateRGBSurfaceWithFormat(0, 1920, 1080, 32, SDL_PIXELFORMAT_RGBA32);
  assert(s);
  for (y = 0; y < 1080; y++)
    memcpy((char *)s->pixels + y * s->pitch, pix + (1079 - y) * 1920 * 4, 1920 * 4);
  assert(SDL_SaveBMP(s, name_str) == 0);
  SDL_FreeSurface(s);
  free(pix);
  SDL_GL_SwapWindow(win);
  printf("captura: %s  (%d desenhos gfx no quadro)\n", name_str, gfx_n_rect);
}

static void screen(void) {
  GfxRect a = { NV_CONTENT_PAD, 70.0f, 1060.0f, 0 };
  GfxRect b = { NV_CONTENT_PAD + 1120.0f, 70.0f,
                NV_SCREEN_W - NV_CONTENT_PAD * 2 - 1120.0f, 0 };
  series_quotes_draw(a);
  series_quotes_draw_facts(b);
}

int main(int argc, char **argv) {
  const char *out2 = argc > 1 ? argv[1] : "/tmp/nuvio-seriefrases";
  char name_str[600];
  SDL_Window *w;
  SDL_GLContext gl;
  int i;

  assert(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) == 0);
  IMG_Init(IMG_INIT_PNG | IMG_INIT_JPG);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
#ifndef __APPLE__  /* NV_GL_ES_LINUX: on Linux the app draws with GLES2, like the TV */
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
#endif
  w = SDL_CreateWindow("Nuvio: frases e ficha", SDL_WINDOWPOS_CENTERED,
                       SDL_WINDOWPOS_CENTERED, 1920, 1080,
                       SDL_WINDOW_OPENGL | SDL_WINDOW_SHOWN);
  assert(w);
  gl = SDL_GL_CreateContext(w);
  assert(gl);
  SDL_GL_SetSwapInterval(0);
  glViewport(0, 0, 1920, 1080);
  gfx_size_target(1920, 1080);
  assert(gfx_start());
  assert(txt_start("deploy/app", 1));
  tex_start(16);

  // ONE CAPTURE PER FOCUS SHAPE, and not just one. The focus surface is the
  // only rectangle in the list and its height comes from the text wrapping: if
  // it is wrong, it is wrong DIFFERENTLY for each line shape, and a single
  // capture would hide three of the four errors. The first three show the SAME
  // list with the focus moving, so each also serves as a capture of the
  // UNFOCUSED state of the other four lines.
  { static const struct { int sel; const char *name_str; } CASES[] = {
      { 0, "foco-longo"    },  // foco numa fala de tres linhas
      { 1, "foco-curto"    },  // focus on a one-line quote
      { 2, "foco-sem-nome" },  // focus on a quote without a speaker
      { 3, "foco-cortado"  }   // focus on the line that overflows and ends with "…"
    };
    size_t c;
    for (c = 0; c < sizeof CASES / sizeof *CASES; c++) {
      load(LINES, 5, SHEET, 5, "Título de Exemplo (filme)", 1, CASES[c].sel);
      for (i = 0; i < 60; i++) {
        SDL_PumpEvents();
        txt_new_frame();
        tex_new_frame();
        gfx_new_frame();
        glClearColor(NV_COLOR_BG_R, NV_COLOR_BG_G, NV_COLOR_BG_B, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        screen();
        if (i < 59) SDL_GL_SwapWindow(w);
      }
      snprintf(name_str, sizeof name_str, "%s-%s.bmp", out2, CASES[c].name_str);
      write_out(name_str, w);
    } }

  // THE EMPTY STATE, which is the common one for series: the section must SAY
  // that the source does not have the page, and not stay blank looking like a
  // defect.
  nPhrases = nFacts = 0;
  pageWq[0] = 0;
  for (i = 0; i < 40; i++) {
    SDL_PumpEvents();
    txt_new_frame();
    tex_new_frame();
    gfx_new_frame();
    glClearColor(NV_COLOR_BG_R, NV_COLOR_BG_G, NV_COLOR_BG_B, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    screen();
    if (i < 39) SDL_GL_SwapWindow(w);
  }
  snprintf(name_str, sizeof name_str, "%s-vazio.bmp", out2);
  write_out(name_str, w);

  SDL_GL_DeleteContext(gl);
  SDL_DestroyWindow(w);
  SDL_Quit();
  return 0;
}
