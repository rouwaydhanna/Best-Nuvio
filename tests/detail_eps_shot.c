// CAPTURE OF THE SEASON AND EPISODE ROWS on the title page, with no network at
// all.
//
// WHY THIS CAPTURE EXISTS, and tests/detail_secoes_shot.c isn't enough: that
// one looks at the BOTTOM sections (audience and quotes) and pins a single
// series, fully aired and with no history. What decides the quality of the two
// top rows are exactly the states it doesn't have:
//
//   a season with episodes that HAVEN'T AIRED YET — the card draws them the
//     same as an episode you just haven't watched, and the list invites opening
//     something that doesn't exist;
//   a WHOLE season watched, and another with NOTHING watched — the two extremes
//     of the season's progress line;
//   the history that DIDN'T ARRIVE, which is different from "nothing watched"
//     and can't be drawn as zero (vistoep_estado returns -1, see vistoep.h);
//   a season of 24 episodes, where the row really scrolls;
//   a MOVIE, which has neither season nor episode and where both rows must
//     disappear entirely.
//
// THE FLOOR IS THE WORK'S ART AT 15%, and not a flat black. The test items
// carry `backdrop`, so detail.c follows the real path (desenhaArteDetalhe with
// `1 - 0.85 * pg`). A capture on a flat background approves a veil, translucent
// badge and progress bar that on the TV appear over a face — it has already
// happened in this repository.
//
// NO NETWORK: extras.h is intercepted by #define before the include of
// detail.c (same recipe as tests/detail_secoes_shot.c). The watched map comes
// from the REAL module (vistoep.c), seeded here by vistoep_definir — the same
// path Trakt's reading uses, just without Trakt.
//
//   bash tests/detail_eps_shot.sh /tmp/nuvio-deteps
#include <SDL2/SDL.h>
#include <SDL2/SDL_image.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

// --- INTERCEPTION OF extras.h -----------------------------------------------
// Only what the season and episode rows query. The rest of the module stays
// on; these names are swapped BEFORE the include, so the swap applies to
// detail.c and nothing else.
#define extras_pedir             fx_pedir
#define extras_carregando        fx_carregando
#define extras_n_temporadas      fx_n_temporadas
#define extras_temporada_numero  fx_temporada_numero
#define extras_n_eps             fx_n_eps
#define extras_ep_numero         fx_ep_numero
#define extras_ep_nota           fx_ep_nota
#define extras_n_comentarios     fx_n_comentarios
#define extras_n_comentarios_ep  fx_n_comentarios_ep
#define extras_n_relacionados    fx_n_relacionados
#define extras_n_colecao         fx_n_colecao
#define extras_n_estudios        fx_n_estudios
#define extras_n_trailers        fx_n_trailers
#define extras_trailer_yt        fx_trailer_yt
#define extras_trailer_nome      fx_trailer_nome
#define extras_trailer_miniatura fx_trailer_miniatura
#define extras_nota_trakt        fx_nota_trakt
#define extras_ep_visto          fx_ep_visto
#define extras_progresso_pronto  fx_progresso_pronto
#define extras_progresso_serie   fx_progresso_serie
#define extras_proximo_episodio  fx_proximo_episodio
#define extras_agenda_temporada  fx_agenda_temporada
#define extras_agenda_episodio   fx_agenda_episodio
#define extras_agenda_data       fx_agenda_data
#define extras_agenda_status     fx_agenda_status

// --- BLUR SPY (#133) --------------------------------------------------------
// gfx_desfocado is swapped only inside detail.c: the spy notes WHICH art the
// page asked for blurred and forwards to the real module (gfx.c), which
// generates the real copy on the GL — the capture shows the result, the spy
// proves the rule.
#define gfx_desfocado fx_desfocado

#include "../src/detail.c"

#undef gfx_desfocado
GLuint gfx_desfocado(GLuint src, const char *chave);
#define FX_DESF_MAX 64
static char fxDesf[FX_DESF_MAX][160];
static int  fxDesfN, fxDesfOk;
GLuint fx_desfocado(GLuint src, const char *chave) {
  GLuint t = gfx_desfocado(src, chave);
  int i;
  if (t) fxDesfOk++;
  for (i = 0; i < fxDesfN; i++) if (!strcmp(fxDesf[i], chave ? chave : "")) break;
  if (i == fxDesfN && fxDesfN < FX_DESF_MAX)
    snprintf(fxDesf[fxDesfN++], sizeof fxDesf[0], "%s", chave ? chave : "");
  return t;
}
static int fxDesfPediu(const char *chave) {
  for (int i = 0; i < fxDesfN; i++) if (!strcmp(fxDesf[i], chave)) return 1;
  return 0;
}

#include "dados.h"

// --- THE TEST SERIES ---------------------------------------------------------
//
// T1: 10 episodes from 2024, all aired.
// T2: 12 episodes from 2025, all aired.
// T3: 24 WEEKLY episodes from 2026 — the long season, airing: from E12 on it
//     hasn't aired yet, and that's what the TMDB schedule publishes
//     (next_episode_to_air = T3E12).
//
// THE ASSEMBLY'S CONSISTENCY IS PART OF THE TEST. This file's first version put
// the next episode in T2 AND gave T3 past dates — a series that still has T2 to
// air can't have T3 on air, and the capture showed the result: 24 cards with
// "ESTREIA" and the watched badge on the same card. The defect was in the
// assembly, not the drawing, but it only showed up because the photo was
// looked at.
#define IMDB_SERIE "tt0903747"
#define IMDB_FILME "tt0133093"

#define T1_N 10
#define T2_N 12
#define T3_N 24
#define T3_PROX_EP 12         // first UNAIRED one of T3

static const int TEMP_NUM[3] = { 1, 2, 3 };
static const int TEMP_N[3]   = { T1_N, T2_N, T3_N };

// Estado do duble, trocado entre capturas.
static int agendaLigada = 1;   // did TMDB answer with next_episode_to_air?
static int progVis, progExib;  // extras_progresso_serie

void fx_pedir(const char *imdb, int serie, long tmdbId) {
  (void)imdb; (void)serie; (void)tmdbId;
}
int fx_carregando(void)       { return 0; }
int fx_n_comentarios(void)    { return 0; }
int fx_n_comentarios_ep(void) { return 0; }
int fx_n_relacionados(void)   { return 0; }
int fx_n_colecao(void)        { return 0; }
int fx_n_estudios(void)       { return 0; }
int fx_nota_trakt(void)       { return 82; }

static int ehSerieDeEnsaio(void) {
  const CatItem *ci = cat_item(idx);
  return ci && !strcmp(ci->imdb, IMDB_SERIE);
}
// SERIES TRAILERS (#123): the row the series layout didn't have. The first is
// the most recent season's, as extras.c orders it.
static int trailersLigados;
static const char *const TR_NOME[] = {
  "Season 3 Official Trailer", "Season 2 Teaser", "Season 1 Official Trailer" };
static const char *const TR_MINI[] = {
  "deploy/app/art/27.jpg", "deploy/app/art/07.jpg", "deploy/app/art/03.jpg" };
// Movie too: the row is the same in both layouts, and so is the focus on it.
int fx_n_trailers(void) { return trailersLigados ? 3 : 0; }
const char *fx_trailer_yt(int i) { return (i >= 0 && i < fx_n_trailers()) ? "s3TrailerEN" : ""; }
const char *fx_trailer_nome(int i) { return (i >= 0 && i < fx_n_trailers()) ? TR_NOME[i] : ""; }
const char *fx_trailer_miniatura(int i) { return (i >= 0 && i < fx_n_trailers()) ? TR_MINI[i] : ""; }

int fx_n_temporadas(void) { return ehSerieDeEnsaio() ? 3 : 0; }
int fx_temporada_numero(int t) {
  return (t >= 0 && t < 3) ? TEMP_NUM[t] : 0;
}
int fx_n_eps(int t) {
  if (!ehSerieDeEnsaio() || t < 0 || t >= 3) return 0;
  return TEMP_N[t];
}
int fx_ep_numero(int t, int i) { (void)t; return i + 1; }
// Plausible and VARIED ratings — the card shows the "Trakt 8.1" badge only when
// there is a rating. An unaired episode has no rating, and it's the double that
// has to say so: inventing 7.8 for an episode that hasn't aired would be the
// defect the capture exists to catch.
int fx_ep_nota(int t, int i) {
  if (t == 2 && i + 1 >= T3_PROX_EP && agendaLigada) return 0;
  return 74 + ((i * 3 + t * 5) % 16);
}

// Trakt's map lives in vistoep.c in this test; extras_ep_visto is the OLD
// source and keeps answering "don't know" so it doesn't compete with it.
int fx_ep_visto(int temporada, int episodio) { (void)temporada; (void)episodio; return 0; }
int fx_progresso_pronto(void) { return 0; }
int fx_proximo_episodio(int *t, int *e) { (void)t; (void)e; return 0; }
int fx_progresso_serie(int *vistosEp, int *exibidos) {
  if (progExib <= 0) return 0;
  if (vistosEp) *vistosEp = progVis;
  if (exibidos) *exibidos = progExib;
  return 1;
}

// THE SCHEDULE: TMDB says which is the NEXT episode to premiere. It's the only
// "hasn't aired yet" signal the page has without spending any request — see the
// note in desenhaEpisodio.
int fx_agenda_temporada(void) { return agendaLigada && ehSerieDeEnsaio() ? 3 : 0; }
int fx_agenda_episodio(void)  { return agendaLigada && ehSerieDeEnsaio() ? T3_PROX_EP : 0; }
const char *fx_agenda_data(void) {
  return agendaLigada && ehSerieDeEnsaio() ? "2026-09-23" : "";
}
const char *fx_agenda_status(void) {
  return ehSerieDeEnsaio() ? "returning series" : "Released";
}

// --- CATALOGO DE ENSAIO ------------------------------------------------------

static CatItem itens[2];
static CatEp   episodios[T1_N + T2_N + T3_N];

// Dates spelled out, as Cinemeta delivers them after desc_data_extenso. T3 airs
// on Tuesdays: the first eleven have already passed (today is 17/09/2026) and
// from E12 on they're in the future — the same boundary the schedule publishes.
static const char *DATA_T3[T3_N] = {
  "7 de julho de 2026",       "14 de julho de 2026",
  "21 de julho de 2026",      "28 de julho de 2026",
  "4 de agosto de 2026",      "11 de agosto de 2026",
  "18 de agosto de 2026",     "25 de agosto de 2026",
  "1 de setembro de 2026",    "8 de setembro de 2026",
  "15 de setembro de 2026",   "23 de setembro de 2026",
  "30 de setembro de 2026",   "6 de outubro de 2026",
  "13 de outubro de 2026",    "20 de outubro de 2026",
  "27 de outubro de 2026",    "3 de novembro de 2026",
  "10 de novembro de 2026",   "17 de novembro de 2026",
  "24 de novembro de 2026",   "1 de dezembro de 2026",
  "8 de dezembro de 2026",    "15 de dezembro de 2026"
};

static const char *SINOPSE_ENSAIO =
  "Sinopse de enchimento do episodio, comprida o bastante para ocupar as tres "
  "linhas que o card reserva e mostrar onde o bloco corta, que e o unico jeito "
  "de julgar se o rodape ainda respira.";

static void montarCatalogo(void) {
  CatFileira fil;
  int i, t, n = 0;
  memset(itens, 0, sizeof itens);
  memset(episodios, 0, sizeof episodios);
  memset(&fil, 0, sizeof fil);

  snprintf(itens[0].titulo, sizeof itens[0].titulo, "Série de Ensaio");
  snprintf(itens[0].imdb, sizeof itens[0].imdb, IMDB_SERIE);
  snprintf(itens[0].tipo, sizeof itens[0].tipo, "series");
  snprintf(itens[0].genero, sizeof itens[0].genero,
           "Programa de TV · Drama · Suspense");
  snprintf(itens[0].meta, sizeof itens[0].meta, "2024 · 3 temporadas");
  snprintf(itens[0].sinopse, sizeof itens[0].sinopse,
           "Sinopse de enchimento, comprida o bastante para ocupar as linhas "
           "que o heroi reserva para ela e empurrar a pilha de meta para a "
           "base da tela, como acontece num titulo de verdade.");
  snprintf(itens[0].classificacao, sizeof itens[0].classificacao, "16");
  snprintf(itens[0].pais, sizeof itens[0].pais, "Brasil");
  // THE REAL FLOOR: the work's art, which detail.c fades to 15%. See the top.
  snprintf(itens[0].backdrop, sizeof itens[0].backdrop, "deploy/app/art/03.jpg");
  itens[0].nota = 89;
  for (t = 0; t < 3; t++) itens[0].temporadas[t] = TEMP_NUM[t];
  itens[0].nTemporadas = 3;
  for (i = 0; i < 6; i++) {
    snprintf(itens[0].elenco[i].nome, sizeof itens[0].elenco[i].nome,
             "Elenco de Ensaio %d", i + 1);
    snprintf(itens[0].elenco[i].papel, sizeof itens[0].elenco[i].papel,
             "Papel %d", i + 1);
  }
  itens[0].nElenco = 6;

  snprintf(itens[1].titulo, sizeof itens[1].titulo, "Filme de Ensaio");
  snprintf(itens[1].imdb, sizeof itens[1].imdb, IMDB_FILME);
  snprintf(itens[1].tipo, sizeof itens[1].tipo, "movie");
  snprintf(itens[1].genero, sizeof itens[1].genero, "Filme · Ficção científica");
  snprintf(itens[1].meta, sizeof itens[1].meta, "1999 · 2 h 16 min");
  snprintf(itens[1].sinopse, sizeof itens[1].sinopse,
           "Sinopse de enchimento do filme, comprida o bastante para o bloco de "
           "texto do heroi ficar com a altura que tem num titulo de verdade.");
  snprintf(itens[1].classificacao, sizeof itens[1].classificacao, "14");
  snprintf(itens[1].pais, sizeof itens[1].pais, "Estados Unidos");
  snprintf(itens[1].backdrop, sizeof itens[1].backdrop, "deploy/app/art/07.jpg");
  itens[1].nota = 87;
  for (i = 0; i < 6; i++) {
    snprintf(itens[1].elenco[i].nome, sizeof itens[1].elenco[i].nome,
             "Elenco de Ensaio %d", i + 1);
    snprintf(itens[1].elenco[i].papel, sizeof itens[1].elenco[i].papel,
             "Papel %d", i + 1);
  }
  itens[1].nElenco = 6;

  // NUVIO_SHOT_EN=1: the hero capture goes into the release notes in English.
  // The title becomes the package ART's (27.jpg is Locke & Key's), with a short
  // synopsis written here, instead of a test name in Portuguese over another
  // work's art.
  { const char *en = getenv("NUVIO_SHOT_EN");
    if (en && *en == '1') {
      snprintf(itens[0].titulo, sizeof itens[0].titulo, "Locke & Key");
      snprintf(itens[0].genero, sizeof itens[0].genero, "TV Show · Drama · Fantasy");
      snprintf(itens[0].meta, sizeof itens[0].meta, "2020 · 3 seasons");
      snprintf(itens[0].sinopse, sizeof itens[0].sinopse,
               "After a family tragedy, three siblings move into their "
               "ancestral home and find magical keys hidden in its walls, "
               "each one unlocking a different power and a darker secret.");
      snprintf(itens[0].classificacao, sizeof itens[0].classificacao, "14");
      snprintf(itens[0].pais, sizeof itens[0].pais, "United States");
      snprintf(itens[0].backdrop, sizeof itens[0].backdrop, "deploy/app/art/27.jpg");
      itens[0].nota = 73;
    } }

  fil.ini = 0; fil.n = 2;
  snprintf(fil.titulo, sizeof fil.titulo, "Ensaio");
  snprintf(fil.tipo, sizeof fil.tipo, "series");
  cat_definir_tudo(itens, 2, &fil, 1);

  for (t = 0; t < 3; t++) {
    for (i = 0; i < TEMP_N[t]; i++) {
      CatEp *e = &episodios[n++];
      e->temporada = TEMP_NUM[t];
      e->episodio  = i + 1;
      snprintf(e->nome, sizeof e->nome, "Título do episódio %d", i + 1);
      snprintf(e->duracao, sizeof e->duracao, "%d min", 42 + (i % 7));
      snprintf(e->sinopse, sizeof e->sinopse, "%s", SINOPSE_ENSAIO);
      if (t == 2) snprintf(e->data, sizeof e->data, "%s", DATA_T3[i]);
      else snprintf(e->data, sizeof e->data, "%d de março de %d",
                    1 + (i % 28), 2024 + t);
    }
  }
  cat_definir_episodios(0, episodios, n);
}

// --- WATCHED MAP -------------------------------------------------------------
// Through the REAL module. `ate` = how many of the season's episodes are marked
// as watched; the others go in as EXPLICIT 0, which is what Trakt's reading does
// (vistoep_ler_progresso writes both states). Not calling this function for a
// series leaves the map at "don't know", which is the fourth state and has its
// own capture.
static void semear(int temporada, int nEps, int ate) {
  int i;
  for (i = 1; i <= nEps; i++)
    vistoep_definir(IMDB_SERIE, temporada, i, i <= ate);
}

// --- CAPTURA -----------------------------------------------------------------

static SDL_Window *janela;
// Hidden window and drawing into an FBO (explorar_shot's pattern): nothing
// appears on the screen of whoever runs it.
static GLuint fbo, fboTex;

static void gravar(const char *nome) {
  unsigned char *pix = (unsigned char *)malloc(1920 * 1080 * 4);
  SDL_Surface *s;
  int y;
  assert(pix);
  glFinish();
  glBindFramebuffer(GL_FRAMEBUFFER, fbo);
  glReadPixels(0, 0, 1920, 1080, GL_RGBA, GL_UNSIGNED_BYTE, pix);
  s = SDL_CreateRGBSurfaceWithFormat(0, 1920, 1080, 32, SDL_PIXELFORMAT_RGBA32);
  assert(s);
  for (y = 0; y < 1080; y++)
    memcpy((char *)s->pixels + y * s->pitch, pix + (1079 - y) * 1920 * 4,
           1920 * 4);
  assert(IMG_SavePNG(s, nome) == 0);
  SDL_FreeSurface(s);
  free(pix);
  printf("captura: %s  (%d desenhos gfx no quadro)\n", nome, gfx_n_rect);
}

// One frame isn't enough: text.c rasterizes at most TXT_POR_QUADRO lines per
// frame, and tex.c is still decoding the background art. Repeating is what the
// device does in the screen's first frames.
static int parado;
static void quadros(int n) {
  int i;
  for (i = 0; i < n; i++) {
    SDL_PumpEvents();
    // PUMP BEFORE ANYTHING ELSE, as main.c does. Without this nothing decodes: the
    // texture queue only advances inside tex_bombear, and the capture would come
    // out with the backdrop art and the episode thumbnails in gray — back to the
    // flat floor this file exists to avoid.
    tex_bombear(3);
    if (!parado) detail_atualizar(1.0f / 60.0f, SDL_GetTicks());
    txt_novo_quadro();
    tex_novo_quadro();
    gfx_novo_quadro();
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glViewport(0, 0, 1920, 1080);
    glClearColor(NV_COR_FUNDO_R, NV_COR_FUNDO_G, NV_COR_FUNDO_B, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    detail_desenhar(SDL_GetTicks());
  }
}

// Opens the page for item `i` and leaves the focus on SEASON `tc` (column of the
// seasons row). detail_atualizar rewrites `temporada` from the column every
// frame, so pinning the variable is useless — the focus is what chooses.
static void abrir(int i, int tc) {
  HomeItem hi;
  memset(&hi, 0, sizeof hi);
  hi.indice = i;
  hi.rect.x = 0; hi.rect.y = 0; hi.rect.w = NV_TELA_W; hi.rect.h = NV_TELA_H;
  hi.titulo = itens[i].titulo;
  hi.genero = itens[i].genero;
  hi.meta = itens[i].meta;
  parado = 0;
  detail_abrir(&hi);
  nivel = 1;
  foco.fileira = SEC_TEMPORADAS;
  foco.coluna = tc;
  quadros(120);
}

// Goes down to the episodes row, on the requested column.
static void nosEpisodios(int col) {
  foco.fileira = SEC_EPISODIOS;
  foco.coluna = col;
  quadros(120);
}

int main(int argc, char **argv) {
  const char *saida = argc > 1 ? argv[1] : "/tmp/nuvio-deteps";
  char nome[600];
  SDL_GLContext gl;

  SDL_SetHint("SDL_MAC_BACKGROUND_APP", "1");
  assert(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) == 0);
  IMG_Init(IMG_INIT_PNG | IMG_INIT_JPG);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
#ifndef __APPLE__  /* NV_GL_ES_LINUX: on Linux the app draws with GLES2, like the TV */
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
#endif
  janela = SDL_CreateWindow("Nuvio: temporadas e episodios", 0, 0, 64, 64,
                            SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
  assert(janela);
  gl = SDL_GL_CreateContext(janela);
  assert(gl);
  glGenTextures(1, &fboTex);
  glBindTexture(GL_TEXTURE_2D, fboTex);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1920, 1080, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
  glGenFramebuffers(1, &fbo);
  glBindFramebuffer(GL_FRAMEBUFFER, fbo);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, fboTex, 0);
  assert(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE);
  SDL_GL_SetSwapInterval(0);
  glViewport(0, 0, 1920, 1080);
  gfx_tamanho_alvo(1920, 1080);
  assert(gfx_iniciar());
  assert(txt_iniciar("deploy/app", 1));
  tex_iniciar(16);
  gfx_icones_dir("deploy/app/art");   // the watched card's check is an icon (#74)
  ajustes_iniciar();
  dados_iniciar("deploy/app/art");
  // IN PORTUGUESE, and not the factory default. `valor[AJ_IDIOMA]` is born at 1
  // (English) and the capture came out with "Season 2 / EPISODE 9 / Cast & Crew"
  // — what needs judging here is the width of the phrases the owner sees on his
  // TV, and those are the Portuguese ones, which are the long ones ("ainda não
  // exibidos" against "not aired yet"). Writing the file and calling ajustes_dir
  // is the module's real path; there is no API to pin an option from outside.
  { char cam[600]; FILE *f;
    snprintf(cam, sizeof cam, "%s/ajustes.txt", dados_dir());
    f = fopen(cam, "w");
    assert(f);
    fprintf(f, "idioma 0\n");
    fclose(f);
    ajustes_dir(dados_dir()); }

  montarCatalogo();

  // --- 1. HISTORY DIDN'T ARRIVE. Nothing was seeded: vistoep_estado returns -1
  //        for everything. No check, and the season can't claim "0 watched".
  progVis = progExib = 0;
  abrir(0, 0);
  snprintf(nome, sizeof nome, "%s-1-t1-sem-historico.png", saida);
  gravar(nome);

  // --- 2. NOTHING WATCHED, but KNOWN: the map exists and says 0. A different state.
  semear(1, T1_N, 0);
  semear(2, T2_N, 0);
  semear(3, T3_N, 0);
  progVis = 0; progExib = T1_N + T2_N + (T3_PROX_EP - 1);
  abrir(0, 0);
  snprintf(nome, sizeof nome, "%s-2-t1-nada-visto.png", saida);
  gravar(nome);

  // --- 3. TEMPORADA INTEIRA VISTA.
  semear(1, T1_N, T1_N);
  progVis = T1_N; progExib = T1_N + T2_N + (T3_PROX_EP - 1);
  abrir(0, 0);
  snprintf(nome, sizeof nome, "%s-3-t1-tudo-visto.png", saida);
  gravar(nome);

  // --- 4. THE LONG SEASON IS AIRING, with the focus ON THE SEASON: the line above
  //        the pills must give all three counts at once.
  semear(3, T3_N, T3_PROX_EP - 1);      // everything that has already aired, watched
  progVis = T1_N + (T3_PROX_EP - 1); progExib = T1_N + T2_N + (T3_PROX_EP - 1);
  abrir(0, 2);
  snprintf(nome, sizeof nome, "%s-4-t3-temporada-em-exibicao.png", saida);
  gravar(nome);

  // --- 5. THE SAME T3 with the focus ON THE BOUNDARY: the last aired and the first
  //        unaired, side by side. It's the comparison that decides whether the
  //        mark works — a single card never proves a difference.
  nosEpisodios(T3_PROX_EP - 2);
  snprintf(nome, sizeof nome, "%s-5-t3-fronteira-exibido-e-nao.png", saida);
  gravar(nome);

  // --- 6. And the first UNAIRED one in FOCUS: the white ring over a card the
  //        person can't open is the most dangerous case of the batch.
  nosEpisodios(T3_PROX_EP - 1);
  snprintf(nome, sizeof nome, "%s-6-t3-nao-exibido-focado.png", saida);
  gravar(nome);

  // --- 7. SCHEDULE ABSENT (TMDB didn't answer, or the series has no published next
  //        episode). The page MUST NOT guess: the same cards go back to being
  //        ordinary episodes, and that's right — asserting "unaired" without a
  //        source is the defect PRODUCT.md forbids.
  agendaLigada = 0;
  abrir(0, 2);
  nosEpisodios(T3_PROX_EP - 2);
  snprintf(nome, sizeof nome, "%s-7-t3-sem-agenda.png", saida);
  gravar(nome);
  agendaLigada = 1;

  // --- 8. T2, a WHOLE season on air and half watched: the common case, with no
  //        "unaired" clause at all.
  semear(2, T2_N, 5);
  progVis = T1_N + 5 + (T3_PROX_EP - 1);
  abrir(0, 1);
  snprintf(nome, sizeof nome, "%s-8-t2-metade-vista.png", saida);
  gravar(nome);

  // --- 9. T3 in the MIDDLE of the row: with 24 cards it really scrolls, and the
  //        watched check and the premiere mark have to follow the scroll.
  abrir(0, 2);
  nosEpisodios(15);
  snprintf(nome, sizeof nome, "%s-9-t3-meio-da-fileira.png", saida);
  gravar(nome);

  // --- 10. MOVIE: neither season nor episode. Both rows disappear and the page
  //         stacks the movie's own sections.
  abrir(1, 0);
  foco.fileira = SEC_ELENCO; foco.coluna = 0;
  quadros(120);
  snprintf(nome, sizeof nome, "%s-10-filme.png", saida);
  gravar(nome);

  // --- 13. SERIES WITH TRAILERS (#123): the row stacked below the cast, with the
  //         "Trailers" header, and the focus on the first card.
  trailersLigados = 1;
  abrir(0, 2);
  foco.fileira = SEC_TRAILERS; foco.coluna = 0;
  quadros(150);
  snprintf(nome, sizeof nome, "%s-13-serie-trailers.png", saida);
  gravar(nome);
  // --- 14. THE SAME series back on the episodes: seasons and episodes in the
  //         usual place with the new row down below.
  nosEpisodios(3);
  snprintf(nome, sizeof nome, "%s-14-serie-trailers-episodios.png", saida);
  gravar(nome);
  // --- 15. MOVIE WITH TRAILERS, focus on the SECOND card: the highlight ring must
  //         appear only on it, and the first stays at rest.
  abrir(1, 0);
  foco.fileira = SEC_TRAILERS; foco.coluna = 1;
  quadros(150);
  snprintf(nome, sizeof nome, "%s-15-filme-trailers.png", saida);
  gravar(nome);
  trailersLigados = 0;

  // --- 11. HERO BUTTONS IN THE HIGHLIGHT COLOR (20/09/2026: "no button is getting
  //         the accent color"). Violet is DARK: the ink over it must come out
  //         WHITE; on 12, light crimson, dark ink.
  { char cam[600]; FILE *f;
    snprintf(cam, sizeof cam, "%s/ajustes.txt", dados_dir());
    f = fopen(cam, "w"); assert(f);
    fprintf(f, "idioma 1\nselected_theme 3\n"); fclose(f);   // in English: it's the release notes capture
    ajustes_dir(dados_dir()); }
  abrir(0, 0);
  nivel = 0; botao = 0; quadros(120);
  snprintf(nome, sizeof nome, "%s-11-hero-violeta-primario.png", saida);
  gravar(nome);
  botao = 1; quadros(120);
  snprintf(nome, sizeof nome, "%s-11-hero-violeta-circular.png", saida);
  gravar(nome);
  { char cam[600]; FILE *f;
    snprintf(cam, sizeof cam, "%s/ajustes.txt", dados_dir());
    f = fopen(cam, "w"); assert(f);
    fprintf(f, "idioma 1\nselected_theme 7\n"); fclose(f);
    ajustes_dir(dados_dir()); }
  botao = 0; quadros(60);
  snprintf(nome, sizeof nome, "%s-12-hero-dourado-primario.png", saida);
  gravar(nome);
  // --- 12b. SHUFFLE (2026-12-07): the last circular on a series, focused.
  botao = nBotoes() - 1; quadros(120);
  snprintf(nome, sizeof nome, "%s-12b-serie-aleatorio.png", saida);
  gravar(nome);
  botao = 0;

  // --- 16/17. TRAILERS IN ENGLISH with crimson highlight (theme 7): the ring
  //            follows the chosen color, not the factory white.
  trailersLigados = 1;
  abrir(0, 2);
  foco.fileira = SEC_TRAILERS; foco.coluna = 0;
  quadros(150);
  snprintf(nome, sizeof nome, "%s-16-serie-trailers-en.png", saida);
  gravar(nome);
  abrir(1, 0);
  foco.fileira = SEC_TRAILERS; foco.coluna = 1;
  quadros(150);
  snprintf(nome, sizeof nome, "%s-17-filme-trailers-en.png", saida);
  gravar(nome);
  trailersLigados = 0;

  // --- 18/19. BLUR UNWATCHED (#133). The setting existed on the screen and on the
  //            account and NOTHING read it: the card came out sharp on every
  //            platform. T2 gets a different still per episode (the spy
  //            identifies the card by the art) and is watched up to E5, as in
  //            step 8.
  //            18 = setting off: nothing asked blurred, sharp cards.
  //            19 = on: E1..E5 (watched, with check) sharp; from E6 on
  //                 blurred.
  { int t2ini = T1_N, k;
    static char stills[T2_N][64];
    for (k = 0; k < T2_N; k++) {
      snprintf(stills[k], sizeof stills[k], "deploy/app/art/ep/%s_1_%02d.jpg",
               k < 8 ? "00" : "01", k < 8 ? k + 1 : k - 7);
      snprintf(episodios[t2ini + k].thumb, sizeof episodios[0].thumb, "%s", stills[k]);
    }
    cat_definir_episodios(0, episodios, T1_N + T2_N + T3_N);
    semear(2, T2_N, 5);
    { char cam[600]; FILE *f;
      snprintf(cam, sizeof cam, "%s/ajustes.txt", dados_dir());
      f = fopen(cam, "w"); assert(f);
      fprintf(f, "idioma 0\nblurUnwatchedEpisodes 1\n"); fclose(f);
      ajustes_dir(dados_dir()); }
    assert(!ajustes_desfocar_nao_assistidos());
    fxDesfN = fxDesfOk = 0;
    abrir(0, 1);
    nosEpisodios(4);
    snprintf(nome, sizeof nome, "%s-18-t2-desfoque-desligado.png", saida);
    gravar(nome);
    assert(fxDesfN == 0);

    { char cam[600]; FILE *f;
      snprintf(cam, sizeof cam, "%s/ajustes.txt", dados_dir());
      f = fopen(cam, "w"); assert(f);
      fprintf(f, "idioma 0\nblurUnwatchedEpisodes 0\n"); fclose(f);
      ajustes_dir(dados_dir()); }
    assert(ajustes_desfocar_nao_assistidos());
    fxDesfN = fxDesfOk = 0;
    abrir(0, 1);
    nosEpisodios(4);
    snprintf(nome, sizeof nome, "%s-19-t2-desfoque-nao-assistidos.png", saida);
    gravar(nome);
    // Vistos: nunca pedidos desfocados.
    for (k = 0; k < 5; k++)
      if (fxDesfPediu(stills[k])) {
        printf("FALHA: E%d visto foi desfocado\n", k + 1);
        return 1;
      }
    // Unwatched on screen (focus on E5 leaves E6 and E7 to the right): blurred.
    if (!fxDesfPediu(stills[5]) || !fxDesfPediu(stills[6])) {
      printf("FALHA: E6/E7 nao vistos sairam nitidos (%d artes pedidas)\n", fxDesfN);
      return 1;
    }
    // And the copy really exists on the GL, not just the request.
    if (fxDesfOk == 0) { printf("FALHA: gfx_desfocado nunca devolveu textura\n"); return 1; }
    printf("desfoque: %d artes desfocadas, %d desenhos com a copia pronta\n",
           fxDesfN, fxDesfOk);
  }


  // --- 20. HOLD OK ON AN EPISODE CARD (2026-12-07): the ring fills on the card
  //         while OK is down and the watched menu opens AT the threshold, not
  //         on release. The release afterwards must not choose anything.
  { SDL_Event ev; Uint32 t0;
    abrir(0, 0);
    nosEpisodios(2);
    memset(&ev, 0, sizeof ev);
    ev.type = SDL_KEYDOWN; ev.key.keysym.sym = SDLK_RETURN;
    detail_evento(&ev);
    t0 = SDL_GetTicks();
    while (SDL_GetTicks() - t0 < 470) { quadros(1); SDL_Delay(8); }
    assert(!episodios_menu_aberto());
    snprintf(nome, sizeof nome, "%s-20a-segurando-episodio.png", saida);
    gravar(nome);
    // (Saving the PNG above can take longer than the whole hold: run frames
    // until the threshold.)
    { int nq; for (nq = 0; nq < 200 && !episodios_menu_aberto(); nq++) { quadros(1); SDL_Delay(8); } }
    if (SDL_GetTicks() - t0 < NV_HOLD_MS) { printf("FALHA: menu abriu antes do limiar\n"); return 1; }
    if (!episodios_menu_aberto()) { printf("FALHA: menu nao abriu no limiar\n"); return 1; }
    quadros(1);
    { Uint32 t1 = SDL_GetTicks(); while (SDL_GetTicks() - t1 < 90) { quadros(1); SDL_Delay(8); } }
    snprintf(nome, sizeof nome, "%s-20b-menu-abrindo.png", saida);
    gravar(nome);
    // Auto-repeat while still held: ignored. Then the release.
    ev.key.repeat = 1; detail_evento(&ev);
    ev.type = SDL_KEYUP; ev.key.repeat = 0; detail_evento(&ev);
    if (!episodios_menu_aberto()) { printf("FALHA: soltar fechou/escolheu no menu\n"); return 1; }
    { Uint32 t1 = SDL_GetTicks(); while (SDL_GetTicks() - t1 < 600) { quadros(1); SDL_Delay(8); } }
    snprintf(nome, sizeof nome, "%s-20c-menu-aberto.png", saida);
    gravar(nome);
    memset(&ev, 0, sizeof ev);
    ev.type = SDL_KEYDOWN; ev.key.keysym.sym = SDLK_DOWN; detail_evento(&ev);
    { Uint32 t1 = SDL_GetTicks(); while (SDL_GetTicks() - t1 < 60) { quadros(1); SDL_Delay(8); } }
    snprintf(nome, sizeof nome, "%s-20d-menu-foco-andando.png", saida);
    gravar(nome);
    ev.key.keysym.sym = SDLK_ESCAPE; detail_evento(&ev);
    quadros(60);
    // A short tap after a cancelled hold (arrow while held) does not open it.
    ev.key.keysym.sym = SDLK_RETURN; detail_evento(&ev);
    ev.key.keysym.sym = SDLK_RIGHT; detail_evento(&ev);
    t0 = SDL_GetTicks();
    while (SDL_GetTicks() - t0 < NV_HOLD_MS + 100) { quadros(1); SDL_Delay(8); }
    if (episodios_menu_aberto()) { printf("FALHA: seta nao cancelou o segurar\n"); return 1; }
    printf("segurar episodio: ok\n");
  }

  SDL_GL_DeleteContext(gl);
  SDL_DestroyWindow(janela);
  SDL_Quit();
  return 0;
}
