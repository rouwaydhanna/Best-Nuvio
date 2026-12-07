#include "pausao.h"
#include "catalogo.h"
#include "ajustes.h"
#include "gfx.h"
#include "text.h"
#include "anim.h"
#include "layout.h"
#include "artehero.h"
#include "tex_cache.h"
#include "badges.h"
#include "imdbep.h"
#include "player.h"
#include <stdio.h>
#include <string.h>
#include <time.h>

// The web's five seconds (playerScreen.js:567). It's not a matter of taste: it's
// what separates "I paused for a moment" from "I paused to read". Shortening it makes the panel
// jump in the face of someone who only adjusted the volume.
#define PAUSAO_ESPERA_MS  5000u

// Same measures as Enhanced webOS's pause overlay at 1920x1080.
#define PAUSAO_X          56.0f
#define PAUSAO_LARG     1808.0f
#define PAUSAO_LD_SIN     40.0f
#define PAUSAO_SIN_LINHAS     4
#define PAUSAO_TETO       80.0f
#define PAUSAO_CHIP_H     44.0f
#define PAUSAO_CHIP_PAD   18.0f
#define PAUSAO_CHIP_GAP   10.0f

#define PAUSAO_ELENCO_MAX 8

static int    visivel;
static float  anim;            // 0..1, a entrada por mola
static Uint32 desdeQuando;     // when the condition started to hold; 0 = it doesn't hold
static int    idxItem = -1;
static char   epLinha[220];
// QUICK INFO (Roro's pick, 2026-12-07): asked for with a key, so it comes up at
// once and even with the automatic pause screen switched off.
static int    jaPedido, forcado;

void pausao_ja(void) { jaPedido = 1; }

void pausao_fechar(void) {
  visivel = 0;
  anim = 0.0f;
  desdeQuando = 0;
  jaPedido = forcado = 0;
  idxItem = -1;
  epLinha[0] = 0;
}

void pausao_atualizar(float dt, Uint32 agora, int podeSubir, int idx,
                      const char *linhaEp) {
  idxItem = idx;
  snprintf(epLinha, sizeof epLinha, "%s", linhaEp ? linhaEp : "");

  // The setting is checked HERE and not on open: turning the option off with the panel
  // up must bring the panel down, and not only apply to the next movie.
  if (podeSubir && jaPedido) { visivel = 1; forcado = 1; }
  jaPedido = 0;
  if (!podeSubir) forcado = 0;
  if (forcado) {
    // asked for: stays until a key or the condition drops
  } else if (!podeSubir || !ajustes_pausa_overlay()) {
    // schedulePauseOverlay/syncPauseOverlayState (:7397): a condition that drops
    // brings the panel down and RESETS the clock. Rearming from where it stopped would make a
    // sequence of short pauses add up to five seconds and the panel come up by itself
    // in the middle of a scene.
    visivel = 0;
    desdeQuando = 0;
  } else {
    if (!desdeQuando) desdeQuando = agora;
    if (!visivel && agora - desdeQuando >= PAUSAO_ESPERA_MS) visivel = 1;
  }

  anim = anim_mola(anim, visivel ? 1.0f : 0.0f, dt,
                   visivel ? NV_MOLA_FOCO : NV_MOLA_DESFOCO);
  if (!visivel && anim < 0.004f) anim = 0.0f;
}

// While the panel is still leaving it stays drawn, but is already NOT
// visible to whoever asks: if it were, the player would keep the controls
// collapsed during the exit and the bar would only come back after the fade.
int pausao_visivel(void) { return visivel; }

// Any key in the player restarts the 5 s wait: the pause screen comes up 5 s
// after the LAST interaction, not 5 s after pausing. Before this it came up
// in the middle of browsing the paused controls and swallowed them.
void pausao_adiar(void) { if (!visivel) desdeQuando = 0; }

int pausao_evento(const SDL_Event *e) {
  SDL_Keycode k;
  if (!visivel || !e || e->type != SDL_KEYDOWN) return PAUSAO_LIVRE;
  k = e->key.keysym.sym;

  // Back is NOT handled here, and that is a deliberate divergence from the web. There
  // (:22138) Back brings the panel down and still goes on to the next rule;
  // here Back is the only way out of playback, and stealing the first press to
  // close an informational panel would make the person press twice to leave
  // a movie. Whoever wants to leave, leaves.
  if (k == SDLK_ESCAPE || k == SDLK_AC_BACK || k == SDLK_BACKSPACE ||
      k == SDLK_DELETE) return PAUSAO_LIVRE;

  visivel = 0;
  desdeQuando = 0;
  forcado = 0;

  // playerScreen.js:22212 — OK/Play with the panel up brings the panel down AND
  // resumes. It's the obvious gesture: someone looking at the sheet and pressing the center wants
  // to go back to the movie, not just close a box.
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE)
    return PAUSAO_RETOMAR;

  // Any other key (:22218): brings the panel down and gives the controls back. The
  // 5s clock restarts by itself on the next `pausao_atualizar`, because
  // `desdeQuando` was zeroed — which is the web's `schedulePauseOverlay()`.
  return PAUSAO_CONSUMIU;
}

void pausao_desenhar(Uint32 agora, float baseY) {
  const CatItem *c;
  float a = anim, y, alt = 0.0f, hSin = 0.0f, larg;
  float logoW = 0.0f, logoH = 0.0f;
  GLuint logo = 0;
  const char *marca;
  char meta[192];
  const char *sepEp = NULL;
  TxtLinha lKick, lTit, lMeta, lEp, lCast;
  int temMeta = 0, temEp = 0, temCast, i, notaT = 0, notaE = 0;
  char etiq[24] = "";
  (void)agora;
  (void)baseY;

  if (a <= 0.004f) return;
  c = cat_item(idxItem);
  if (!c) return;

  larg = PAUSAO_LARG;
  marca = artehero_logo_sessao(c);
  logo = marca ? tex_obter_larg_qualquer(marca, 520) : 0;
  if (logo) {
    float ar = tex_aspecto(marca);
    logoW = 520.0f;
    logoH = ar > 0.0f ? logoW / ar : 120.0f;
    if (logoH > 120.0f) { logoH = 120.0f; logoW = logoH * ar; }
  }
  lKick = txt_linha(TXT_MINI, "VOCÊ ESTÁ ASSISTINDO", 214, 216, 222, 255);
  lTit  = txt_linha_corta(TXT_TITULO2, c->titulo, 255, 255, 255, 255, larg);
  alt = (float)lKick.h + 14.0f + (logo ? logoH : (float)lTit.h) + 14.0f;

  meta[0] = 0;
  // Enhanced shows only the year and the episode code, without genre/seasons.
  if (c->meta[0] && c->meta[0] >= '0' && c->meta[0] <= '9')
    snprintf(meta, sizeof meta, "%.4s", c->meta);
  if (epLinha[0]) {
    const char *sep = strstr(epLinha, " · ");
    size_t n = sep ? (size_t)(sep - epLinha) : strlen(epLinha);
    sepEp = sep;
    if (n > 0 && n < 32) {
      char cod[32];
      snprintf(cod, sizeof cod, "%.*s", (int)n, epLinha);
      if (meta[0]) {
        char junto[192];
        snprintf(junto, sizeof junto, "%s • %s", meta, cod);
        snprintf(meta, sizeof meta, "%s", junto);
      } else {
        snprintf(meta, sizeof meta, "%s", cod);
      }
    }
  }
  if (meta[0]) {
    lMeta = txt_linha_corta(TXT_PG_FIM, meta, 232, 234, 240, 255, larg);
    temMeta = 1;
    alt += (float)lMeta.h + 14.0f;
  }
  if (sepEp && sepEp[3]) {
    lEp = txt_linha_corta(TXT_PLR_CORPO, sepEp + 3, 240, 241, 246, 255, larg);
    temEp = 1;
    alt += (float)lEp.h + 14.0f;
  }
  // x = -1 measures without drawing. It's the same resource detail.c uses to know the
  // height of the synopsis before deciding the rest of the column.
  if (c->sinopse[0]) {
    hSin = txt_bloco(TXT_DET_SIN, c->sinopse, 214, 216, 222, -1.0f, 0.0f,
                     larg, PAUSAO_LD_SIN, 0.0f, PAUSAO_SIN_LINHAS);
    alt += hSin + 14.0f;
  }
  // RATINGS ROW (Roro, 2026-12-06): the title's IMDb rating and, on a series,
  // the playing episode's — "[IMDb] 9.0   [S6 E6] 8.7".
  notaT = !badge_imdb_visivel() ? 0 : c->nota > 0 ? c->nota : imdbep_nota_titulo(c->imdb);
  if (epLinha[0] && badge_imdb_visivel()) {
    int t = 0, e = 0;
    player_episodio_atual(&t, &e);
    if (t > 0 && e > 0) {
      notaE = imdbep_nota(c->imdb, t, e);
      badge_imdb_ep_etiqueta(etiq, sizeof etiq, t, e);
    }
  }
  if (notaT > 0 || notaE > 0) alt += BADGE_H + 14.0f;
  temCast = c->nElenco > 0;
  if (temCast) {
    lCast = txt_linha(TXT_MINI, "Elenco", 226, 228, 234, 255);
    alt += 20.0f + (float)lCast.h + 12.0f + PAUSAO_CHIP_H;
  }
  y = (NV_TELA_H - alt) * 0.5f;
  if (y < PAUSAO_TETO) y = PAUSAO_TETO;

  // The shadow covers the whole scene, like the CSS's two ramps. A single shader
  // composes the fall toward the bottom and the right without the cost of blur on the TV's GPU.
  { GfxRect tela = {0, 0, NV_TELA_W, NV_TELA_H};
    gfx_cor(tela, 0, 0, 0, 0, 0.28f * a);
    gfx_rect(tela, 0, GFX_VEU, 0, 0, 0, 0, 0, 0, 0, 0.72f * a); }
  { time_t t = time(NULL); struct tm lt; char hora[8];
    localtime_r(&t, &lt); strftime(hora, sizeof hora, "%H:%M", &lt);
    TxtLinha lh = txt_linha(TXT_PG_RELOGIO, hora, 255, 255, 255, 255);
    txt_desenhar_alpha(lh, NV_TELA_W - PAUSAO_X - lh.w, PAUSAO_X, a * 0.90f); }

  txt_desenhar_alpha(lKick, PAUSAO_X, y, a * 0.64f);
  y += lKick.h + 14.0f;
  if (logo) {
    gfx_rect((GfxRect){PAUSAO_X, y, logoW, logoH}, logo,
             tex_marca_escura(marca) ? GFX_MARCA : GFX_TEXTO,
             0, 0, 0, 0, 1, 1, 1, a);
    y += logoH + 14.0f;
  } else {
    txt_desenhar_alpha(lTit, PAUSAO_X, y, a);
    y += lTit.h + 14.0f;
  }
  if (temMeta) { txt_desenhar_alpha(lMeta, PAUSAO_X, y, a * 0.72f); y += lMeta.h + 14.0f; }
  if (temEp)   { txt_desenhar_alpha(lEp, PAUSAO_X, y, a * 0.94f); y += lEp.h + 14.0f; }
  if (notaT > 0 || notaE > 0) {
    float x = PAUSAO_X;
    if (notaT > 0) x += badge_imdb(x, y, notaT, 0, a) + 18.0f;
    if (notaE > 0) badge_imdb_ep(x, y, etiq, notaE, 0, a);
    y += BADGE_H + 14.0f;
  }
  if (hSin > 0.0f) {
    // STEP BETWEEN LINES, not the gap between them. The previous value was 8, and
    // so the synopsis's two lines were drawn almost on top of each other —
    // the "tangled text" in the photo. 40 is the same step the title page uses
    // for this style (NV_DETW2_LD_SIN).
    txt_bloco(TXT_DET_SIN, c->sinopse, 214, 216, 222, PAUSAO_X, y, larg,
              PAUSAO_LD_SIN, a * 0.84f, PAUSAO_SIN_LINHAS);
    y += hSin + 14.0f;
  }

  // CAST. Chips with only the NAME, like the web's .player-pause-cast-chip
  // (:7480) — the character's role is in the CatItem, but the web doesn't show it
  // on this screen and adding it would double the width of each chip.
  if (temCast) {
    float x = PAUSAO_X;
    y += 20.0f;
    txt_desenhar_alpha(lCast, PAUSAO_X, y, a * 0.58f);
    y += lCast.h + 12.0f;
    for (i = 0; i < c->nElenco && i < PAUSAO_ELENCO_MAX; i++) {
      TxtLinha l = txt_linha(TXT_MINI, c->elenco[i].nome, 240, 241, 246, 255);
      float w = (float)l.w + PAUSAO_CHIP_PAD * 2.0f;
      GfxRect chip;
      if (x + w > PAUSAO_X + larg) break;   // a single row
      chip.x = x; chip.y = y; chip.w = w; chip.h = PAUSAO_CHIP_H;
      gfx_cor(chip, 12.0f / PAUSAO_CHIP_H, 1, 1, 1, 0.10f * a);
      txt_desenhar_alpha(l, x + PAUSAO_CHIP_PAD,
                         y + (PAUSAO_CHIP_H - (float)l.h) * 0.5f, a * 0.92f);
      x += w + PAUSAO_CHIP_GAP;
    }
  }
}
