// CAPTURE OF THE Guide's CHANNEL CARD, in BOTH states, no network.
//
// It exists because of a request from the owner (16/09) that can only be checked by looking: "remove the
// border when it is not selected" and "change the channel logo background, make it only
// white and black, and the selected one will also be one or the other".
//
// The "border" was the 92x92 tile painted in a color derived from the logo itself.
// It is gone; the card now has two colors and the logo follows. This capture
// proves both halves:
//
//   unfocused: almost-black card, WHITE logo
//   focused:   white card,        ALMOST-BLACK logo
//
// TWO FAKE LOGOS, and both cases matter:
//   recortado.png  transparent background, opaque mark — goes through GFX_BRAND and
//                  inverts together with the card;
//   comfundo.png   opaque black square with the white mark (the case of the HBO Max
//                  in the photo) — goes through GFX_TEXT, because tinting it by full
//                  alpha would draw a flat block in place of the mark.
//
// Includes src/guide.c: drawCard and the channel list are static, and seeding
// from inside is the only way to photograph the card without an addon up.
#include "../src/guide.c"
#include "guide_reminder.h"
#include "gfx.h"
#include "text.h"
#include "tex_cache.h"
#include <SDL2/SDL_image.h>
#include <assert.h>

static void capture(const char *name_str, SDL_Window *win) {
  int i;
  time_t nowT = time(NULL);
  for (i = 0; i < 90; i++) {
    SDL_PumpEvents();
    txt_new_frame();
    tex_new_frame();
    tex_pump(6);
    gfx_new_frame();
    glClearColor(0.051f, 0.051f, 0.051f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    // The two states SIDE BY SIDE, so the comparison is a single photo.
    drawCard(&channels[0], 120.0f, 120.0f, 0.0f, 1.0f, nowT);
    drawCard(&channels[1], 120.0f + G_CARD_W + 40.0f, 120.0f, 1.0f, 1.0f, nowT);
    drawCard(&channels[2], 120.0f, 120.0f + G_CARD_H + 40.0f, 0.0f, 1.0f, nowT);
    drawCard(&channels[3], 120.0f + G_CARD_W + 40.0f,
                 120.0f + G_CARD_H + 40.0f, 1.0f, 1.0f, nowT);
    { TxtLine l = txt_line(TXT_CAPTION,
        "esquerda: sem foco   direita: com foco   "
        "linha 1: logo recortado   linha 2: logo com fundo proprio",
        170, 172, 180, 255);
      txt_draw(l, 120.0f, 120.0f + (G_CARD_H + 40.0f) * 2.0f + 10.0f); }
    if (i == 89) {
      unsigned char *pix = malloc(1920 * 1080 * 4);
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
    }
    SDL_GL_SwapWindow(win);
  }
  printf("captura: %s\n", name_str);
}

// THE WHOLE GUIDE SCREEN, and not just the card. It exists because the owner reported "tv
// guide is not opening" on a night when BOTH channel addons were down
// (FrostView returning 408 in half a second, Minha TV not answering the catalog
// in 40 s), and the question the log does not answer is what shows up on screen when
// there is no channel at all: the "no catalog" sentence or a black rectangle.
//
// `estado` and `nChannels` are statics of guide.c, which this test includes — hence
// the case can be staged with no addon up and without waiting for two timeouts.
static void captureScreen(const char *name_str, SDL_Window *win, int withChannels) {
  int i;
  for (i = 0; i < 90; i++) {
    SDL_PumpEvents();
    txt_new_frame();
    tex_new_frame();
    tex_pump(6);
    gfx_new_frame();
    glClearColor(0.051f, 0.051f, 0.051f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    guide_draw(SDL_GetTicks());
    glem_draw(SDL_GetTicks());
    if (i == 89) {
      unsigned char *pix = malloc(1920 * 1080 * 4);
      SDL_Surface *s;
      int y;
      assert(pix);
      glReadPixels(0, 0, 1920, 1080, GL_RGBA, GL_UNSIGNED_BYTE, pix);
      s = SDL_CreateRGBSurfaceWithFormat(0, 1920, 1080, 32,
                                         SDL_PIXELFORMAT_RGBA32);
      assert(s);
      for (y = 0; y < 1080; y++)
        memcpy((char *)s->pixels + y * s->pitch,
               pix + (1079 - y) * 1920 * 4, 1920 * 4);
      assert(SDL_SaveBMP(s, name_str) == 0);
      SDL_FreeSurface(s);
      free(pix);
    }
    SDL_GL_SwapWindow(win);
  }
  (void)withChannels;
  printf("captura: %s\n", name_str);
}

static void putsChannel(int i, const char *name_str, const char *logo) {
  snprintf(channels[i].id, sizeof channels[i].id, "c%d", i);
  snprintf(channels[i].name_str, sizeof channels[i].name_str, "%s", name_str);
  snprintf(channels[i].logo, sizeof channels[i].logo, "%s", logo);
  channels[i].desc[0] = 0;
  channels[i].cat = 0;
  channels[i].epg = -2;      // no real schedule: the card shows "AO VIVO"
  channels[i].fav = i == 1;
}

// FAKE SCHEDULE for the guide screen (25/09/2026): the hero and the grid can
// only be checked with a real program on air, and the network does not enter the test. The
// XMLTV is built relative to the current half hour, so the "now" line always falls
// in the first third of the window, as on the TV. Channels and titles are
// invented; no account data passes through here.
static void xtv(char *dst, time_t t) {
  struct tm *m = gmtime(&t);
  strftime(dst, 24, "%Y%m%d%H%M%S +0000", m);
}
static void seedEpg(void) {
  static const struct { const char *channel; int ini, end_pos; const char *title_text; } P[] = {
    { "Globo.RJ.br", -40, 25, "Jornal da Noite" },
    { "Globo.RJ.br", 25, 95, "Novela das Nove" },
    { "Globo.RJ.br", 95, 185, "Cinema Especial: A Grande Viagem" },
    { "SporTV.br", -70, 50, "Futebol ao Vivo: Rio x Sao Paulo" },
    { "SporTV.br", 50, 80, "Resenha" },
    { "SporTV.br", 80, 200, "Tenis: Final do Aberto" },
    { "GNT.br", -10, 20, "Receitas Rapidas" },
    { "GNT.br", 20, 50, "Casa Nova" },
    { "GNT.br", 50, 80, "Viagem Curta" },
    { "GNT.br", 80, 140, "Papo de Sofa" },
    { "Cartoon.Network.br", -15, 5, "Desenho A" },
    { "Cartoon.Network.br", 5, 25, "Desenho B" },
    { "Cartoon.Network.br", 25, 45, "Desenho C" },
    { "Cartoon.Network.br", 45, 105, "Maratona de Aventuras" },
    { "Discovery.br", -55, 35, "Engenharia Extrema" },
    { "Discovery.br", 35, 125, "Vida Selvagem" },
  };
  char *xml = malloc(20000), ini[24], end_pos[24];
  size_t n = 0;
  unsigned k;
  assert(xml);
  n += (size_t)snprintf(xml + n, 20000 - n, "%s",
    "<?xml version=\"1.0\"?><tv>"
    "<channel id=\"Globo.RJ.br\"><display-name>Globo RJ</display-name></channel>"
    "<channel id=\"SporTV.br\"><display-name>SporTV</display-name></channel>"
    "<channel id=\"GNT.br\"><display-name>GNT</display-name></channel>"
    "<channel id=\"Cartoon.Network.br\"><display-name>Cartoon Network</display-name></channel>"
    "<channel id=\"Discovery.br\"><display-name>Discovery</display-name></channel>");
  for (k = 0; k < sizeof P / sizeof P[0]; k++) {
    xtv(ini, time(NULL) + (time_t)P[k].ini * 60);
    xtv(end_pos, time(NULL) + (time_t)P[k].end_pos * 60);
    n += (size_t)snprintf(xml + n, 20000 - n,
      "<programme channel=\"%s\" start=\"%s\" stop=\"%s\"><title>%s</title></programme>",
      P[k].channel, ini, end_pos, P[k].title_text);
  }
  snprintf(xml + n, 20000 - n, "</tv>");
  assert(epg_xml_process(xml) == (int)(sizeof P / sizeof P[0]));
  free(xml);
}

// Builds the guide's list: two categories, channels with and without a schedule.
static void seedGuide(void) {
  // logo: 0 cut out (one-tone silhouette), 1 with its own background, 2 TILE (light
  // rounded square with a transparent margin and a dark mark — the
  // format that became a cream block on the C9), 3 file that DOES NOT EXIST (the
  // logo that fails: the dark tile with the initials has to appear).
  static const char *LOGO[] = {
    "tests/fixtures/logos/recortado.png", "tests/fixtures/logos/comfundo.png",
    "tests/fixtures/logos/azulejo.png", "tests/fixtures/logos/nao-existe.png",
  };
  static const struct { const char *name_str; int cat; int logo; } C[] = {
    { "Globo RJ", 0, 2 }, { "SporTV", 1, 2 }, { "GE TV", 1, 3 },
    { "GNT", 0, 1 }, { "Cartoon Network", 0, 3 }, { "Canal Recortado HD", 0, 0 },
    { "Discovery", 0, 2 }, { "Canal 24h Classicos", 0, 3 },
  };
  int i, n = (int)(sizeof C / sizeof C[0]), w = 0, c;
  // Ordem publicada = agrupada por categoria, como pack() deixa.
  for (c = 0; c < 2; c++)
    for (i = 0; i < n; i++) {
      if (C[i].cat != c) continue;
      putsChannel(w, C[i].name_str, LOGO[C[i].logo]);
      channels[w].cat = c; channels[w].epg = -1; channels[w].fav = 0;
      w++;
    }
  // The addon's template (measured on the C9): becomes badges + "8 fontes", without the
  // repeated "Categoria:". GE TV carries free text, which must go as it came.
  snprintf(channels[0].desc, sizeof channels[0].desc, "%s",
           "Categoria: Abertos Qualidades: 4K, FHD, HD, SD 8 fonte(s)");
  snprintf(channels[3].desc, sizeof channels[3].desc, "%s",
           "Categoria: Abertos 1 fonte(s)");
  snprintf(channels[7].desc, sizeof channels[7].desc, "%s",
           "Canal de esportes com jogos ao vivo, resenha e bastidores.");
  channels[1].fav = 1;
  nChannels = w;
  snprintf(cats[0], sizeof cats[0], "%s", "Broadcast");
  snprintf(cats[1], sizeof cats[1], "%s", "Sports");
  nCats = 2;
  catIni[0] = 0; catN[0] = 6;
  catIni[1] = 6; catN[1] = 2;
  nFavOrd = 0;
}

int main(int argc, char **argv) {
  const char *out2 = argc > 1 ? argv[1] : "/tmp/nuvio-guia";
  char name_str[600];
  SDL_Window *w;
  SDL_GLContext gl;

  assert(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) == 0);
  IMG_Init(IMG_INIT_PNG | IMG_INIT_JPG);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
#ifndef __APPLE__  /* NV_GL_ES_LINUX: on Linux the app draws with GLES2, like the TV */
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
#endif
  w = SDL_CreateWindow("Nuvio: cartao de canal", SDL_WINDOWPOS_CENTERED,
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
  tex_start(64);
  gfx_icons_dir("deploy/app/art");

  putsChannel(0, "Canal Recortado HD", "tests/fixtures/logos/recortado.png");
  putsChannel(1, "Canal Recortado HD", "tests/fixtures/logos/recortado.png");
  putsChannel(2, "Canal Com Fundo HD", "tests/fixtures/logos/comfundo.png");
  putsChannel(3, "Canal Com Fundo HD", "tests/fixtures/logos/comfundo.png");
  nChannels = 4;
  snprintf(cats[0], sizeof cats[0], "%s", "Aberta");
  nCats = 1; catIni[0] = 0; catN[0] = 4;

  // THE DESCRIPTION TEMPLATE in the two measured forms on the C9, and free text.
  { GDesc d;
    assert(descTemplate("Categoria: HBO Qualidades: 4K, FHD, HD, SD 8 fonte(s)", &d));
    assert(d.nq == 4 && !strcmp(d.q[0], "4K") && !strcmp(d.q[3], "SD") && d.sources == 8);
    assert(!d.rest[0]);
    assert(descTemplate("Categoria: Canais 24 Horas 1 fonte(s)", &d));
    assert(d.nq == 0 && d.sources == 1 && !d.rest[0]);
    assert(descTemplate("Filmes o dia todo. Categoria: Filmes Qualidades: HD 2 fonte(s) Sinal SP", &d));
    assert(d.nq == 1 && d.sources == 2 && !strcmp(d.rest, "Filmes o dia todo. Sinal SP"));
    assert(!descTemplate("Canal de esportes com jogos ao vivo.", &d));
    puts("ok: molde da descricao do addon"); }

  snprintf(name_str, sizeof name_str, "%s-cartoes.bmp", out2);
  capture(name_str, w);

  // THE GUIDE SCREEN with a real schedule (hero + grid, 25/09/2026). Three
  // states only the eye checks:
  //   lista-epg      focus on a channel WITH a program: hero with title, time,
  //                  bar and "A seguir"; focused cell with the ring; the
  //                  now line is the veil of the past on the grid;
  //   lista-sem-epg  focus on a channel WITHOUT a schedule: clean hero ("Sem grade de
  //                  programacao") and the single discreet strip on the grid;
  //   lista-topo     focus on the header chips (ring on the Preview chip);
  //   lista-adiante  window advanced 1 h: the hero shows the program of the
  //                  focused cell ("Comeca em ..."), no now line.
  // The video preview does not appear in any capture: the video plane stays
  // BEHIND the GL surface, and glReadPixels only sees the hole. Here it does not even open
  // (no pipeline), so the spot shows the logo — the "no video" state.
  seedEpg();
  seedGuide();
  // REMINDERS: two FUTURE programs marked, one in the current window (Novela
  // das Nove, Globo) and one in the advanced window (Viagem Curta, GNT) — the bell
  // has to appear in both cells, and the hero of the advanced one says "Lembrete
  // marcado".
  reminder_load(1);
  { int k;
    for (k = 0; k < 2; k++) {
      GChannel *c = k ? &channels[1] : &channels[0];
      const char *ttl = k ? "Viagem Curta" : "Novela das Nove";
      EpgProg pp; int e = epgOf(c), j;
      for (j = 0; e >= 0 && j < 8 && epg_next(e, time(NULL), j, &pp); j++)
        if (!strcmp(pp.title_text, ttl)) {
          reminder_toggle(c->id, c->name_str, pp.title_text, c->base, pp.ini, pp.end_pos);
          break;
        }
    } }
  is_open_f = 1; entry = 1.0f; state = G_READY; heroA = 1.0f;
  previewOn = 1; previewRead = 1;
  modeList = 1; modeRead = 1;
  focusLin = 0; focusCol = 0; focusTop = 0; focusRingOk = 0;
  snprintf(name_str, sizeof name_str, "%s-lista-epg.bmp", out2);
  captureScreen(name_str, w, 1);

  focusLin = 1; focusCol = 1; focusRingOk = 0;      // GE TV, sem grade
  // The same scroll computation as guide_update, already settled.
  { float maxY = listHeight() + G_L_FADE - (G_L_BASE - G_L_TOP);
    rolL = listYOf(focusLin, focusCol) - G_L_HEAD - G_L_ROW;
    if (rolL > maxY) rolL = maxY;
    if (rolL < 0.0f) rolL = 0.0f; }
  snprintf(name_str, sizeof name_str, "%s-lista-sem-epg.bmp", out2);
  captureScreen(name_str, w, 1);

  focusLin = 0; focusCol = 1; rolL = 0.0f; focusRingOk = 0;
  focusTop = 1; topCol = G_TOP_PREVIEW; animTop[G_TOP_PREVIEW] = 1.0f;
  snprintf(name_str, sizeof name_str, "%s-lista-topo.bmp", out2);
  captureScreen(name_str, w, 1);
  focusTop = 0; animTop[G_TOP_PREVIEW] = 0.0f;

  windowDesl = 60; focusRingOk = 0;
  snprintf(name_str, sizeof name_str, "%s-lista-adiante.bmp", out2);
  captureScreen(name_str, w, 1);
  windowDesl = 0;

  modeList = 0; focusLin = 0; focusCol = 0; focusRingOk = 0;
  snprintf(name_str, sizeof name_str, "%s-tela.bmp", out2);
  captureScreen(name_str, w, 1);

  // THE REMINDER CARD on top of the screen (what appears anywhere
  // in the app when the program starts), and the short notice for someone already on the
  // channel.
  modeList = 1; focusLin = 0; focusCol = 0; focusRingOk = 0;
  glem_test_card("Novela das Nove", "Globo RJ", 0);
  snprintf(name_str, sizeof name_str, "%s-lembrete-cartao.bmp", out2);
  captureScreen(name_str, w, 1);
  glem_test_card("Novela das Nove", "Globo RJ", 1);
  snprintf(name_str, sizeof name_str, "%s-lembrete-curto.bmp", out2);
  captureScreen(name_str, w, 1);
  glem_test_card("", "", 1); glem_step(10.0f, SDL_GetTicks() + 999999u);
  modeList = 0;

  // THE MINI GUIDE STRIP over the full-screen video: five channels with the
  // focused one in the middle, ruler, now line. Here the "video" is the plain
  // background of the capture — the hardware plane does not appear in glReadPixels.
  is_open_f = 0; overlay = 1; focusLin = 0; focusCol = 3; focusRingOk = 0; bandUlt = SDL_GetTicks();
  snprintf(name_str, sizeof name_str, "%s-faixa.bmp", out2);
  captureScreen(name_str, w, 1);
  overlay = 0; is_open_f = 1; focusCol = 0;

  // THE CATEGORIES PANEL opened by the chip, with 35 sections of long name
  // (the owner's real account has 35): opaque drawer, count on the right, current
  // section marked, filled focus, scroll in the middle.
  { static const char *NC[] = { "Canais 24 Horas", "Canais Abertos", "Canais Esportes",
      "Canais Infantil", "Canais Liga Futsal", "Canais Max", "Canais NBA",
      "Canais Noticias", "Canais Paramount", "Canais PPV", "Canais Prime Video",
      "Canais Reality Shows", "Canais Recordtv", "Canais Religiosos",
      "Canais Series 24h Maratonas Sem Fim", "Canais Sportv", "Canais Telecine",
      "Canais Variedades", "Disney+", "HBO", "Premiere" };
    int k, nc = (int)(sizeof NC / sizeof NC[0]);
    for (k = 0; k < nc; k++) {
      snprintf(cats[k], sizeof cats[k], "%s", NC[k]);
      catIni[k] = k * 2 > 6 ? 6 : k * 2; catN[k] = k % 3 == 0 ? 117 : 4 + k;
    }
    // Only the panel reads catN; the grid is not drawn with focus on it.
    nCats = nc; }
  modeList = 1; focusLin = 0; focusCol = 0; focusRingOk = 0;
  catIsOpen = 2; catFocus = 14; catAnim = 1.0f;
  { float areaH = G_CAT_BASE - G_CAT_TOP;
    catRol = (float)catFocus * G_CAT_ROW - (areaH - G_CAT_ROW) * 0.5f;
    if (catRol > (float)nCats * G_CAT_ROW - areaH) catRol = (float)nCats * G_CAT_ROW - areaH;
    if (catRol < 0.0f) catRol = 0.0f; }
  focusLin = 12;
  snprintf(name_str, sizeof name_str, "%s-lista-categorias.bmp", out2);
  captureScreen(name_str, w, 1);
  // The SAME drawer in the MIDDLE of the list and in the middle of a scroll (catRol off the
  // row multiple): it is the frame from the owner's photo, with a half row
  // under the title and over the footer. Here they must come out faded, not
  // cut in the middle of a letter.
  catFocus = 7; catRol = 3.0f * G_CAT_ROW + 27.0f;
  snprintf(name_str, sizeof name_str, "%s-lista-categorias-meio.bmp", out2);
  captureScreen(name_str, w, 1);
  catIsOpen = 0; catAnim = 0.0f; focusLin = 0;

  nChannels = 0; nCats = 0; nSources2 = 0; sourcesOk = 1; state = G_FAILED;
  failures = 0;
  snprintf(name_str, sizeof name_str, "%s-tela-vazia.bmp", out2);
  captureScreen(name_str, w, 0);

  // The OTHER empty case: the addon IS installed and did not answer. They are two
  // different sentences on purpose — one asks for an installation, the other tells
  // what happened — and only the capture proves the screen picks the right one.
  failures = 2;
  snprintf(name_str, sizeof name_str, "%s-tela-sem-resposta.bmp", out2);
  captureScreen(name_str, w, 0);

  tex_end();
  txt_end();
  gfx_end();
  SDL_GL_DeleteContext(gl);
  SDL_DestroyWindow(w);
  SDL_Quit();
  puts("PASS: capturas do cartao de canal e da tela do guia gravadas.");
  return 0;
}
