// Top navigation: profile on the left, destinations in the middle, bell,
// Settings and clock on the right.
//
// ICON CAPSULE (Roro, 2026-12-07: "should they have icons instead, and expand
// to icon + text when you navigate to one?"). Each tab is a Lucide outline
// icon in a fixed-width cell. ONE cell at a time opens to icon + label: the
// focused tab while the D-pad is in the bar, otherwise the tab whose screen is
// up, so you always see where you are. Cell widths are springs, so the capsule
// breathes as focus moves and the label slides out of the icon (clipped to
// its cell) instead of popping in.
#include "menu.h"
#include "perfis.h"
#include "tex_cache.h"
#include "gfx.h"
#include "text.h"
#include "anim.h"
#include "layout.h"
#include "ajustes.h"
#include "botoes.h"
#include "ponteiro.h"
#include "avisos.h"
#include <stdio.h>
#include <string.h>
#include <time.h>

#define NAV_Y             28.0f
#define NAV_H             72.0f
#define NAV_CELULA_FECHADA 76.0f
#define NAV_ROTULO_GAP     12.0f
#define NAV_ROTULO_FOLGA   22.0f
#define NAV_MARGEM          8.0f
#define NAV_ICONE         34.0f
#define NAV_AVATAR        50.0f
#define NAV_PERFIL_X      76.0f
#define NAV_AJUSTES_X   1734.0f
// Notifications bell, left of Settings (1.6.18 has the same pair).
#define NAV_AVISOS_X    1644.0f
#define NAV_HORA_DIREITA 1882.0f
#define NAV_POP_X         40.0f
#define NAV_POP_Y        112.0f
#define NAV_POP_W        372.0f
#define NAV_POP_LINHA_H   70.0f
#define NAV_ABRIR_MS     280.0f
#define NAV_FECHAR_MS    220.0f

// IDs legados continuam no enum. Ajustes fica fora do grupo central.
static const MenuDestino VISIVEIS[] = {
  MENU_INICIO, MENU_BUSCAR, MENU_DESCUBRIR, MENU_BIBLIOTECA, MENU_AGENDA
};
static const char *ROTULOS[] = {
  "Início", "Busca", "Descobrir", "Biblioteca", "Agenda"
};
static const char *ICONES[] = {
  "nav_house", "nav_search", "nav_compass", "nav_library-big", "nav_calendar-days"
};
#define NAV_MAX_DESTINOS ((int)(sizeof VISIVEIS / sizeof VISIVEIS[0]))
enum { FOCO_PERFIL, FOCO_INICIO, NAV_ITENS = NAV_MAX_DESTINOS + 3 };
static int nDestinos(void) { return ajustes_menu_descobrir() ? 5 : 4; }
// Focus order, left to right: avatar, tabs, bell, Settings.
static int focoAvisos(void) { return nDestinos() + FOCO_INICIO; }
static int focoAjustes(void) { return focoAvisos() + 1; }
static int ehAba(int l) { return l >= FOCO_INICIO && l < focoAvisos(); }
static int indiceReal(int i) { return !ajustes_menu_descobrir() && i >= 2 ? i + 1 : i; }

// 1.6.1 RIGHT-HAND CLUSTER (Settings > Appearance, "Perfil, avisos e relógio à
// direita"): the avatar leaves the empty left corner and joins bell, Settings
// and clock on the right, so everything that is "you" lives in one place and
// the tabs sit alone in the middle. Focus order follows what is on screen:
// tabs, bell, avatar, Settings (Settings stays far right, Roro). Off = the old layout, avatar first.
static int direita(void) { return ajustes_barra_direita(); }
static float perfilX(void)  { return direita() ? 1682.0f : NAV_PERFIL_X; }
static float avisosX(void)  { return direita() ? 1592.0f : NAV_AVISOS_X; }
static float ajustesX(void) { return direita() ? 1772.0f : NAV_AJUSTES_X; }
static float popX(void) { return direita() ? NV_TELA_W - 40.0f - NAV_POP_W : NAV_POP_X; }
// Position of focus line `l` in left-to-right screen order, and back.
static int posicaoDe(int l) {
  if (!direita()) return l;
  if (l == FOCO_PERFIL) return focoAvisos();
  return l == focoAjustes() ? l : l - 1;
}
static int linhaEm(int pos) {
  if (!direita()) return pos;
  if (pos == focoAvisos()) return FOCO_PERFIL;
  return pos == focoAjustes() ? pos : pos + 1;
}

static int aberto;
static int abertoPonteiro;
static int popupAberto, popupLinha;
static int destino = MENU_INICIO;
static int linha;
static int mudou;
static int pediuTrocarPerfil, pediuGerenciar, pediuAvisos;
static float expansao;
static float animFoco[NAV_ITENS];
static float realce, realceVel, realceAlpha;
// focoBarra: 1 while the bar owns the D-pad (rim + brighter glass). animAtivo:
// the underline under the tab whose screen is up.
static float focoBarra, animAtivo[NAV_MAX_DESTINOS];
// abre[i]: 0 = icon only, 1 = icon + label. Spring, see the note at the top.
static float abre[NAV_MAX_DESTINOS], abreVel[NAV_MAX_DESTINOS];

static int indiceVisivel(int d) {
  for (int i = 0; i < nDestinos(); i++) if (VISIVEIS[indiceReal(i)] == d) return i;
  return -1;
}

static float rotuloW(int i) {
  TxtLinha t = txt_linha(TXT_CALLOUT, ROTULOS[indiceReal(i)], 255, 255, 255, 255);
  return t.w;
}
static float celulaW(int i) {
  float e = abre[i] < 0 ? 0 : abre[i] > 1 ? 1 : abre[i];
  return NAV_CELULA_FECHADA + e * (rotuloW(i) + NAV_ROTULO_GAP + NAV_ROTULO_FOLGA - 28.0f);
}
static float largura(void) {
  float w = 2.0f * NAV_MARGEM;
  for (int i = 0; i < nDestinos(); i++) w += celulaW(i);
  return w;
}
// Left edge of cell i, from the capsule's left edge x.
static float celulaX(float x, int i) {
  float cx = x + NAV_MARGEM;
  for (int j = 0; j < i; j++) cx += celulaW(j);
  return cx;
}

static int focoDestino(int d) {
  int i = indiceVisivel(d);
  return d == MENU_AJUSTES ? focoAjustes() : i < 0 ? FOCO_INICIO : i + 1;
}

static int popupPerfis(void) { return perfis_n() > 0 ? perfis_n() : 1; }
static int popupLinhas(void) { return popupPerfis() + 1; }
static float popupAltura(void) { return 20.0f + NAV_POP_LINHA_H * popupLinhas(); }

int menu_iniciar(void) {
  aberto = abertoPonteiro = popupAberto = mudou = 0;
  pediuTrocarPerfil = pediuGerenciar = 0;
  destino = MENU_INICIO;
  linha = FOCO_INICIO;
  expansao = 0;
  realce = realceVel = 0;
  realceAlpha = 0;
  focoBarra = 0;
  for (int i = 0; i < NAV_ITENS; i++) animFoco[i] = 0;
  for (int i = 0; i < NAV_MAX_DESTINOS; i++) animAtivo[i] = abre[i] = abreVel[i] = 0;
  return 1;
}

void menu_abrir(void) {
  if (aberto) return;
  linha = focoDestino(destino);
  aberto = 1;
  abertoPonteiro = 0;
}

void menu_fechar(void) {
  aberto = abertoPonteiro = popupAberto = 0;
  linha = focoDestino(destino);
}

int menu_aberto(void) { return aberto; }
int menu_visivel(void) { return 1; }
int menu_destino(void) { return destino; }
void menu_definir_destino(int d) {
  if (d < 0 || d >= MENU_N) return;
  if (indiceVisivel(d) < 0 && d != MENU_AJUSTES) d = MENU_INICIO;
  destino = d;
  if (!aberto) linha = focoDestino(d);
}
int menu_mudou_destino(void) { int m = mudou; mudou = 0; return m; }
int menu_pediu_trocar_perfil(void) {
  int p = pediuTrocarPerfil;
  pediuTrocarPerfil = 0;
  return p;
}
int menu_pediu_avisos(void) { int p = pediuAvisos; pediuAvisos = 0; return p; }
int menu_pediu_gerenciar_perfis(void) {
  int p = pediuGerenciar;
  pediuGerenciar = 0;
  return p;
}
const char *menu_rotulo(int d) {
  int i = indiceVisivel(d);
  return d == MENU_AJUSTES ? "Ajustes" : i >= 0 ? ROTULOS[indiceReal(i)] : "";
}

static void escolher(void) {
  if (linha == focoAvisos()) {
    // The bell is not a destination: it opens the notification panel over
    // whatever screen is up, and focus goes back to the content.
    pediuAvisos = 1;
    menu_fechar();
    return;
  }
  int novo = linha == focoAjustes() ? MENU_AJUSTES : VISIVEIS[indiceReal(linha - FOCO_INICIO)];
  if (novo != destino) { destino = novo; mudou = 1; }
  // O clique troca a tela, mas o cursor continua sobre a capsula. Recolher
  // aqui fazia os destinos fugirem da mao antes do proximo movimento.
  if (!abertoPonteiro) menu_fechar();
}

void menu_evento(const SDL_Event *e) {
  if (!aberto || e->type != SDL_KEYDOWN) return;
  SDL_Keycode k = e->key.keysym.sym;
  if (k == SDLK_LEFT || k == SDLK_RIGHT || k == SDLK_UP)
    abertoPonteiro = 0;
  if (popupAberto) {
    if (k == SDLK_ESCAPE || k == SDLK_AC_BACK || k == SDLK_BACKSPACE ||
        k == SDLK_DELETE || k == (direita() ? SDLK_RIGHT : SDLK_LEFT)) { popupAberto = 0; return; }
    if (k == SDLK_UP && popupLinha > 0) popupLinha--;
    if (k == SDLK_DOWN && popupLinha < popupLinhas() - 1) popupLinha++;
    if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
      if (popupLinha == popupPerfis()) pediuGerenciar = 1;
      else {
        const ContaPerfil *p = perfis_item(popupLinha);
        if (p && p->indice != perfis_ativo())
          pediuTrocarPerfil = popupLinha + 1; // zero fica reservado a nenhum pedido
      }
      menu_fechar();
    }
    return;
  }
  if (k == SDLK_ESCAPE || k == SDLK_AC_BACK || k == SDLK_BACKSPACE ||
      k == SDLK_DELETE || k == SDLK_DOWN) { menu_fechar(); return; }
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
    if (linha == FOCO_PERFIL) {
      popupAberto = 1;
      popupLinha = perfis_indice_sugerido();
      if (popupLinha < 0 || popupLinha >= popupPerfis()) popupLinha = 0;
    } else escolher();
    return;
  }
  { int pos = posicaoDe(linha);
    if (k == SDLK_LEFT && pos > 0) linha = linhaEm(pos - 1);
    if (k == SDLK_RIGHT && pos < focoAjustes()) linha = linhaEm(pos + 1); }
}

void menu_atualizar(float dt, Uint32 agora) {
  (void)agora;
  if (aberto && abertoPonteiro && !popupAberto) {
    if (!ponteiro_ativo()) menu_fechar();
    else {
      float w = largura();
      float x = (NV_TELA_W - w) * 0.5f;
      float mx = ponteiro_x(), my = ponteiro_y();
      int centro = mx >= x - 12 && mx <= x + w + 12;
      int perfil = mx >= perfilX() - 54 && mx <= perfilX() + 54;
      int ajustes = mx >= avisosX() - 54 && mx <= ajustesX() + 54;
      if (my < NAV_Y - 12 || my > NAV_Y + NAV_H + 12 ||
          (!centro && !perfil && !ajustes)) menu_fechar();
    }
  }
  if (linha > focoAjustes()) linha = focoAjustes();
  if (destino == MENU_DESCUBRIR && !ajustes_menu_descobrir()) {
    destino = MENU_INICIO;
    if (!aberto) linha = FOCO_INICIO;
  }
  int expandir = aberto && !popupAberto && ehAba(linha);
  expansao = anim_rampa(expansao, expandir ? 1.0f : 0.0f, dt,
                        expandir ? NAV_ABRIR_MS : NAV_FECHAR_MS);
  for (int i = 0; i < NAV_ITENS; i++)
    animFoco[i] = anim_mola(animFoco[i], aberto && i == linha ? 1.0f : 0.0f,
                            dt, aberto && i == linha ? NV_MOLA_FOCO : 60.0f);
  // TWO SEPARATE SIGNALS (Roro, 2026-12-05: "no indicator that you've
  // selected a tab", and Settings lit Home too):
  //   - the FOCUS PILL (solid white) only exists while the bar has focus and
  //     sits on a tab; on the avatar, bell or Settings it fades out instead of
  //     falling back to the active tab;
  //   - the ACTIVE TAB is an underline + white text, always on, so you can
  //     tell where you are with the bar idle or with focus elsewhere.
  int alvo = expandir ? linha - FOCO_INICIO : -1;
  if (alvo >= 0 && realceAlpha < .02f) { realce = (float)alvo; realceVel = 0; }
  realceAlpha = anim_mola(realceAlpha, alvo >= 0 ? 1.0f : 0.0f, dt, 24.0f);
  if (alvo >= 0)
    realce = anim_mola2(&realceVel, realce, (float)alvo, dt, 24.0f);
  focoBarra = anim_mola(focoBarra, aberto && !popupAberto ? 1.0f : 0.0f, dt, 24.0f);
  for (int i = 0; i < NAV_MAX_DESTINOS; i++)
    animAtivo[i] = anim_mola(animAtivo[i],
                             i < nDestinos() && VISIVEIS[indiceReal(i)] == destino ? 1.0f : 0.0f,
                             dt, 24.0f);
  realce = anim_clamp(realce, 0.0f, (float)(nDestinos() - 1));
  // Which cell shows its label: the focused tab while the bar has the D-pad
  // (none when focus is on the avatar, bell or Settings), else the active tab.
  int barra = aberto && !popupAberto;
  for (int i = 0; i < NAV_MAX_DESTINOS; i++) {
    int alvoAbre = i < nDestinos() &&
      (barra ? (ehAba(linha) && linha - FOCO_INICIO == i)
             : VISIVEIS[indiceReal(i)] == destino);
    abre[i] = anim_mola2(&abreVel[i], abre[i], alvoAbre ? 1.0f : 0.0f, dt, 22.0f);
  }
}

static void ponteiroLinha(int i, int b) {
  (void)b;
  if (i < 0 || i >= NAV_ITENS || popupAberto) return;
  if (!aberto) menu_abrir();
  abertoPonteiro = 1;
  linha = i;
}
static void ponteiroCentro(int a, int b) {
  (void)a; (void)b;
  if (popupAberto) return;
  if (!aberto) menu_abrir();
  abertoPonteiro = 1;
  if (!ehAba(linha))
    linha = focoDestino(destino == MENU_AJUSTES ? MENU_INICIO : destino);
}
static void ponteiroAbsorver(int a, int b) { (void)a; (void)b; }
static void ponteiroFora(int a, int b) { (void)a; (void)b; menu_fechar(); }
static void ponteiroPopupLinha(int i, int b) {
  (void)b;
  if (popupAberto && i >= 0 && i < popupLinhas()) popupLinha = i;
}
static void ponteiroPopupClicar(int i, int b) {
  (void)b;
  if (!popupAberto || i < 0 || i >= popupLinhas()) return;
  popupLinha = i;
  SDL_Event e = {0};
  e.type = SDL_KEYDOWN;
  e.key.keysym.sym = SDLK_RETURN;
  menu_evento(&e);
}

static void corAvatar(const char *hex, float *r, float *g, float *b) {
  unsigned v;
  *r = 0.12f; *g = 0.53f; *b = 0.90f;
  if (!hex || hex[0] != '#' || strlen(hex) < 7 ||
      sscanf(hex + 1, "%6x", &v) != 1) return;
  *r = ((v >> 16) & 255) / 255.0f;
  *g = ((v >> 8) & 255) / 255.0f;
  *b = (v & 255) / 255.0f;
}

static void desenhaAvatar(const ContaPerfil *p, float cx, float cy, float lado) {
  GfxRect r = {cx - lado * .5f, cy - lado * .5f, lado, lado};
  GLuint tex = p && p->avatarUrl[0] ? tex_obter(p->avatarUrl) : 0;
  if (tex) {
    gfx_tex_aspect_atual = 1.0f;
    gfx_rect(r, tex, GFX_CARD, 0, 0, 0, .5f, 0, 0, 0, 1);
    gfx_tex_aspect_atual = 0.0f;
  } else {
    float cr, cg, cb;
    char ini[4] = "?";
    corAvatar(p ? p->corHex : NULL, &cr, &cg, &cb);
    gfx_cor(r, .5f, cr, cg, cb, 1);
    // No name to take an initial from: a person glyph, never a "?" (it read
    // as "something is wrong" on the 1.6 top bar).
    if (!p || !p->nome[0]) {
      float g = lado * .56f;
      gfx_icone((GfxRect){cx - g * .5f, cy - g * .5f, g, g}, "aj_user-round", 1, 1, 1, 1);
      return;
    }
    if (p && p->nome[0]) {
      ini[0] = p->nome[0]; ini[1] = 0;
      if ((unsigned char)ini[0] >= 0xC0 && p->nome[1]) {
        ini[1] = p->nome[1]; ini[2] = 0;
      }
    }
    TxtLinha t = txt_linha(TXT_CAPTION, ini, 255, 255, 255, 255);
    txt_desenhar(t, cx - t.w * .5f, cy - t.h * .5f);
  }
}

static void desenharPopup(void) {
  int n = popupPerfis();
  float ar, ag, ab;
  int tinta = ajustes_tinta_foco();
  ajustes_acento(&ar, &ag, &ab);
  gfx_cor((GfxRect){popX(), NAV_POP_Y, NAV_POP_W, popupAltura()},
          .085f, .115f, .120f, .130f, .98f);
  for (int i = 0; i < n + 1; i++) {
    float ry = NAV_POP_Y + 10.0f + NAV_POP_LINHA_H * i;
    int focado = popupLinha == i;
    if (focado)
      gfx_cor((GfxRect){popX() + 10, ry + 2, NAV_POP_W - 20, 62},
              .18f, ar, ag, ab, 1);
    if (i == n) {
      gfx_cor((GfxRect){popX() + 18, ry - 4, NAV_POP_W - 36, 1},
              0, 1, 1, 1, .13f);
      gfx_icone((GfxRect){popX() + 28, ry + 17, 32, 32},
                "menu_settings", focado ? tinta / 255.0f : .84f,
                focado ? tinta / 255.0f : .84f,
                focado ? tinta / 255.0f : .84f, 1);
      TxtLinha t = txt_linha(TXT_BODY, "Gerenciar perfis",
                             focado ? tinta : 230, focado ? tinta : 231,
                             focado ? tinta : 233, 255);
      txt_desenhar(t, popX() + 78, ry + 18);
      continue;
    }
    const ContaPerfil *p = perfis_item(i);
    int atual = p && p->indice == perfis_ativo();
    desenhaAvatar(p, popX() + 48, ry + 34, 42);
    const char *nome = p && p->nome[0] ? p->nome : "Perfil principal";
    TxtLinha t = txt_linha_corta(TXT_BODY, nome,
                                focado ? tinta : 242, focado ? tinta : 242,
                                focado ? tinta : 244, 255, NAV_POP_W - 130);
    txt_desenhar(t, popX() + 86, ry + (atual ? 4 : 17));
    if (atual) {
      TxtLinha s = txt_linha(TXT_CAPTION, "Perfil atual",
                             focado ? tinta : 171, focado ? tinta : 174,
                             focado ? tinta : 180, 255);
      txt_desenhar(s, popX() + 86, ry + 36);
    } else if (p && p->temPin) {
      TxtLinha lock = txt_linha(TXT_CAPTION, "PIN",
                                focado ? tinta : 172, focado ? tinta : 175,
                                focado ? tinta : 180, 255);
      txt_desenhar(lock, popX() + NAV_POP_W - lock.w - 26, ry + 19);
    }
  }
}

void menu_desenhar(Uint32 agora) {
  (void)agora;
  float w = largura();
  float x = (NV_TELA_W - w) * .5f;
  float cy = NAV_Y + NAV_H * .5f;
  float ar, ag, ab;
  ajustes_acento(&ar, &ag, &ab);
  float corTinta = ajustes_acento_tinta(NULL, NULL, NULL);
  gfx_vidro_topo_capturar();

  // O menu de perfis toma o ponteiro inteiro. Um clique fora o fecha sem
  // atravessar para o conteudo nem selecionar outro destino por acidente.
  if (ponteiro_ativo()) {
    if (aberto) ponteiro_alvo(0, 0, NV_TELA_W, NV_TELA_H,
                            popupAberto ? NULL : ponteiroFora,
                            popupAberto ? ponteiroFora : NULL, 0, 0);
    if (!popupAberto) {
      ponteiro_alvo(perfilX() - 42, NAV_Y - 4, 84, NAV_H + 8,
                    ponteiroLinha, NULL, FOCO_PERFIL, 0);
      ponteiro_alvo(x, NAV_Y - 4, w, NAV_H + 8,
                    ponteiroCentro, ponteiroAbsorver, 0, 0);
      for (int i = 0; i < nDestinos(); i++)
        ponteiro_alvo(celulaX(x, i), NAV_Y - 4, celulaW(i), NAV_H + 8,
                      ponteiroLinha, NULL, i + FOCO_INICIO, 0);
      ponteiro_alvo(avisosX() - 42, NAV_Y - 4, 84, NAV_H + 8,
                    ponteiroLinha, NULL, focoAvisos(), 0);
      ponteiro_alvo(ajustesX() - 42, NAV_Y - 4, 84, NAV_H + 8,
                    ponteiroLinha, NULL, focoAjustes(), 0);
    } else {
      // A margem do popup absorve o clique. No vao entre avatar e popup, o
      // ponteiro pode passar pelo fundo sem fechar a lista antes da escolha.
      ponteiro_alvo(popX(), NAV_POP_Y, NAV_POP_W, popupAltura(),
                    NULL, NULL, 0, 0);
      for (int i = 0; i < popupLinhas(); i++)
        ponteiro_alvo(popX() + 10, NAV_POP_Y + 10 + i * NAV_POP_LINHA_H,
                      NAV_POP_W - 20, NAV_POP_LINHA_H,
                      ponteiroPopupLinha, ponteiroPopupClicar, i, 0);
    }
  }

  // Perfil isolado a esquerda; o foco desenha um fundo leve e o menu fica
  // ancorado sob ele, como na interface de referencia.
  if (aberto && linha == FOCO_PERFIL && !popupAberto)
    gfx_anel((GfxRect){perfilX() - 34, cy - 34, 68, 68},
             .5f, 3.0f, ar, ag, ab, animFoco[FOCO_PERFIL]);
  desenhaAvatar(perfis_item_ativo(), perfilX(), cy, direita() ? 56.0f : NAV_AVATAR);
  if (popupAberto)
    gfx_anel((GfxRect){perfilX() - 31, cy - 31, 62, 62},
             .5f, 2.0f, ar, ag, ab, 1);

  GfxRect capsula = {x, NAV_Y, w, NAV_H};
  gfx_vidro_topo_desenhar(capsula, .5f);
  // BAR FOCUS: the glass gets brighter and the rim turns into a clear white
  // line, so it is obvious the D-pad is in the top bar and not in the rows.
  if (focoBarra > .01f)
    gfx_cor(capsula, .5f, 1, 1, 1, .07f * focoBarra);
  gfx_anel(capsula, .5f, 1.0f + 1.0f * focoBarra, 1, 1, 1, .10f + .45f * focoBarra);
  if (realceAlpha > .01f) {
    // The pill glides between cells of different widths: interpolate the
    // left edge and the width of the two cells it is between.
    int a = (int)realce, b = a + 1 < nDestinos() ? a + 1 : a;
    float t = realce - (float)a;
    float px = celulaX(x, a) + (celulaX(x, b) - celulaX(x, a)) * t;
    float pw = celulaW(a) + (celulaW(b) - celulaW(a)) * t;
    GfxRect pil = {px + 2, NAV_Y + 6, pw - 4, NAV_H - 12};
    botao_luz(pil, realceAlpha, 1.0f);
    gfx_cor(pil, .5f, 1, 1, 1, .96f * realceAlpha);
  }

  for (int i = 0; i < nDestinos(); i++) {
    float ix = celulaX(x, i), cw = celulaW(i);
    float f = animFoco[i + FOCO_INICIO];
    if (abertoPonteiro && f > .01f && !(aberto && linha == i + FOCO_INICIO))
      gfx_cor((GfxRect){ix + 2, NAV_Y + 6, cw - 4, NAV_H - 12},
              .5f, 1, 1, 1, .08f * f);
    // Ink over the white pill goes dark; the active tab is full white,
    // the others dimmed grey.
    float sobrePilula = 0.0f;
    if (realceAlpha > .01f) {
      float d = realce - (float)i;
      if (d < 0) d = -d;
      sobrePilula = (d < 1.0f ? 1.0f - d : 0.0f) * realceAlpha;
    }
    float ativo = animAtivo[i];
    float claro = .66f + .34f * ativo;
    float e = abre[i] < 0 ? 0 : abre[i] > 1 ? 1 : abre[i];
    // Icon + label, centred as one block; the label's share grows with e.
    float lw = rotuloW(i);
    float bloco = NAV_ICONE + e * (NAV_ROTULO_GAP + lw);
    float bx = ix + (cw - bloco) * .5f;
    float lum = claro + (.08f - claro) * sobrePilula;
    gfx_icone((GfxRect){bx, cy - NAV_ICONE * .5f, NAV_ICONE, NAV_ICONE},
              ICONES[indiceReal(i)], lum, lum, lum, 1);
    if (e > .01f) {
      // TWO FIXED RASTERS, CROSSFADED (see ui notes: the text cache keys on
      // colour, so a per-frame colour would rasterize a new line every frame).
      const char *rot = ROTULOS[indiceReal(i)];
      TxtLinha t = txt_linha(TXT_CALLOUT, rot, 255, 255, 255, 255);
      float tx = bx + NAV_ICONE + NAV_ROTULO_GAP, ty = cy - t.h * .5f;
      // Clip to the cell: the label slides out from under the icon.
      gfx_recorte(ix, NAV_Y, cw - 10.0f, NAV_H);
      float aTxt = e * e;
      txt_desenhar_alpha(t, tx, ty, aTxt * claro * (1.0f - sobrePilula));
      if (sobrePilula > .01f) {
        TxtLinha te = txt_linha(TXT_CALLOUT, rot, 20, 20, 20, 255);
        txt_desenhar_alpha(te, tx, ty, aTxt * sobrePilula);
      }
      gfx_sem_recorte();
    }
    // Active-tab mark: an accent bar exactly as wide as what the cell shows
    // (Roro, 2026-12-07): icon + label when the cell is open, the icon alone
    // when closed. It follows the same spring as the label, so it grows and
    // shrinks with the cell. It grows from the centre in on activation.
    if (ativo > .01f) {
      float uw = bloco * (.6f + .4f * ativo);
      float um = sobrePilula > .5f ? .10f : 1.0f;
      gfx_cor((GfxRect){bx + (bloco - uw) * .5f, NAV_Y + NAV_H - 12.0f, uw, 4.0f},
              .5f, ar * um + (1 - um) * .1f, ag * um + (1 - um) * .1f,
              ab * um + (1 - um) * .1f, ativo);
    }
  }

  // Round buttons right of the capsule: bell (notifications) and Settings.
  // Focused = solid white circle with a dark icon. Settings' own screen
  // being up = the same accent underline the tabs use.
  {
    int novos = avisos_n_novos();
    float bf = animFoco[focoAvisos()];
    GfxRect p = {avisosX() - 34, cy - 34, 68, 68};
    // Same frosted glass as the capsule, so the icon reads over bright art.
    gfx_vidro_topo_desenhar(p, .5f);
    gfx_anel(p, .5f, 1.0f, 1, 1, 1, .10f);
    if (bf > .01f) { botao_luz(p, bf, 1.0f); gfx_cor(p, .5f, 1, 1, 1, .96f * bf); }
    float l = .82f + (.08f - .82f) * bf;
    gfx_icone((GfxRect){avisosX() - 17, cy - 17, 34, 34}, "sino", l, l, l, 1);
    if (novos > 0) {
      char nb[8];
      snprintf(nb, sizeof nb, novos > 9 ? "9+" : "%d", novos);
      TxtLinha bt = txt_linha(TXT_MINI, nb, 255, 255, 255, 255);
      float bw = bt.w + 14.0f < 26.0f ? 26.0f : bt.w + 14.0f;
      GfxRect br = {avisosX() + 6, cy - 32, bw, 26};
      gfx_cor(br, .5f, .90f, .22f, .24f, 1);
      txt_desenhar(bt, br.x + (bw - bt.w) * .5f, br.y + (26.0f - bt.h) * .5f);
    }
  }
  {
    float sf = animFoco[focoAjustes()];
    GfxRect p = {ajustesX() - 34, cy - 34, 68, 68};
    // Same frosted glass as the capsule, so the icon reads over bright art.
    gfx_vidro_topo_desenhar(p, .5f);
    gfx_anel(p, .5f, 1.0f, 1, 1, 1, .10f);
    if (sf > .01f) { botao_luz(p, sf, 1.0f); gfx_cor(p, .5f, 1, 1, 1, .96f * sf); }
    float base = destino == MENU_AJUSTES ? 1.0f : .82f;
    float l = base + (.08f - base) * sf;
    gfx_icone((GfxRect){ajustesX() - 18, cy - 18, 36, 36},
              "menu_settings", l, l, l, 1);
    if (destino == MENU_AJUSTES && sf < .5f)
      gfx_cor((GfxRect){ajustesX() - 16, cy + 26, 32, 4}, .5f, ar, ag, ab, 1);
  }
  (void)corTinta;

  time_t t = time(NULL);
  struct tm local;
  char hora[16] = "--:--";
  if (localtime_r(&t, &local)) strftime(hora, sizeof hora, "%H:%M", &local);
  TxtLinha relogio = txt_linha(TXT_BODY, hora, 180, 184, 190, 255);
  // A soft dark copy under the clock keeps it readable over a bright sky
  // (no glass pill of its own: it is information, not a button).
  { TxtLinha sombra = txt_linha(TXT_BODY, hora, 0, 0, 0, 255);
    txt_desenhar_alpha(sombra, NAV_HORA_DIREITA - relogio.w + 1.5f,
                       cy - relogio.h * .5f + 2.0f, .55f); }
  txt_desenhar(relogio, NAV_HORA_DIREITA - relogio.w,
               cy - relogio.h * .5f);

  if (popupAberto) desenharPopup();
}
