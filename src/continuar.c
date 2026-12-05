#include "continuar.h"
#include "ajustes.h"
#include "idioma.h"
#include "layout.h"
#include "recomenda.h"
#include "badges.h"
#include "text.h"
#include "anim.h"
#include "proximo.h"
#include "trakt.h"
#include "simkl.h"
#include "cwordem.h"
#include <stdio.h>
#include <string.h>
#include <time.h>

void continuar_desenhar(const CatItem *ci, GfxRect r, float raio) {
  CatItem copia;
  ProxSugestao prox;
  int idx;
  if (!ci) return;
  // A seeded episode already finished: the card now announces the NEXT one, when the
  // rule ported from the web allows it (see proximo.h). The decision lives here, and not in the
  // home, because it only changes what this card WRITES — no new row, no
  // extra poster to decode.
  //
  // The PROX_MAX_BUSCAS cap does not need to be enforced here: the row is born
  // with 8 items (trakt_continuar, in descoberta.c), well below it.
  idx = cat_indice_por_imdb(ci->imdb);
  if (idx >= 0 &&
      prox_para_item(ci, cat_episodio(idx, 0), cat_n_episodios(idx),
                     (long long)time(NULL) * 1000LL, &prox)) {
    copia = *ci;
    copia.temporada = prox.temporada;
    copia.episodio  = prox.episodio;
    snprintf(copia.nomeEpisodio, sizeof copia.nomeEpisodio, "%s", prox.nome);
    // The "N min left" badge and the duration are the PREVIOUS episode's and the bar is
    // its progress; neither describes an episode that has not started.
    copia.restanteMin = 0;
    copia.progresso = 0;
    ci = &copia;
  }

  {
  float esc = r.w / NV_DESTAQUE_W;
  float pad = NV_CW_PAD * esc, largura = r.w - pad * 2;
  // The veil's mask has to match that of the art and the focus ring.
  // A fixed radius let the black leak in the four rounded corners.
  gfx_rect(r, 0, GFX_VEU, 0, 0, 0, raio, 0, 0, 0, .85f);

  // A compact rectangle, not a pill. Never invent premiere status.
  if (ci->restanteMin > 0 || (ci->progresso == 0 && (trakt_e_a_seguir(ci->imdb) || simkl_e_a_seguir(ci->imdb)))) {
    char selo[48];
    int h = ci->restanteMin / 60, m = ci->restanteMin % 60;
    // "UP NEXT" and not "53min Remaining": the progress-0 item is the next
    // episode of a series whose last one finished (issue #66) — nobody
    // started watching it, so "remaining" would be a lie.
    // The "up next" that HAS NOT AIRED YET (issue #127) says when it premieres:
    // "Up next" on it promised an episode that cannot be played. Whether it is
    // in the future is the assembly's single decision (cwo_e_futuro), the same one that puts it
    // in "Upcoming episodes".
    char quando[32];
    if (ci->progresso == 0 && cwo_e_futuro(ci->imdb) &&
        cwo_data_curta(cwo_estreia(ci->imdb), (long long)time(NULL) * 1000LL,
                       ajustes_idioma_ingles(), 0, quando, sizeof quando))
      snprintf(selo, sizeof selo, i18n("Estreia %s"), quando);
    else if (ci->progresso == 0 && (trakt_e_a_seguir(ci->imdb) || simkl_e_a_seguir(ci->imdb)))
      snprintf(selo, sizeof selo, "%s", i18n("A seguir"));
    else if (h && m) snprintf(selo, sizeof selo, i18n("%dh %dmin Restantes"), h, m);
    else if (h) snprintf(selo, sizeof selo, i18n("%dh Restantes"), h);
    else snprintf(selo, sizeof selo, i18n("%dmin Restantes"), m);
    // The badge uses Roboto Condensed 500/20, with a compact dark background. The
    // generic badge uses Caption2 400/21 and different spacing from the original card.
    TxtLinha rotulo = txt_linha(TXT_COND_CW_BADGE, selo, 240, 240, 240, 255);
    float bw = rotulo.w + NV_CW_BADGE_PAD_X * 2.0f * esc;
    float bh = rotulo.h + NV_CW_BADGE_PAD_Y * 2.0f * esc;
    if (bw <= largura) {
      GfxRect caixa = {r.x + r.w - pad - bw, r.y + pad, bw, bh};
      float canto = NV_CW_BADGE_RADIUS * esc / (bw < bh ? bw : bh);
      gfx_cor(caixa, canto, 0.075f, 0.075f, 0.075f, 0.88f);
      txt_desenhar_alpha(rotulo, caixa.x + (bw - rotulo.w) * 0.5f,
                        caixa.y + (bh - rotulo.h) * 0.5f, 1.0f);
    }
  }

  // The IMDb badge, at the LOWER RIGHT CORNER (issue #87): the card already had the
  // rating in the CatItem — whoever did not read it was the Trakt decoration — and the row is the
  // only place on the home where it did not show up. The drawing is the same badge as the
  // Saved tab (rec_selo_imdb), on the baseline of the title line and with the same
  // lateral `pad` as the "left" badge. Its width is measured BEFORE the
  // text and comes out of the lines' lane, which shorten instead of going underneath.
  float seloLarg = 0.0f;
  if (ci->nota > 0 && ajustes_notas_home())
    seloLarg = badge_imdb_largura(ci->nota);
  // When the badge exists the text lines lose seloLarg + a gap of
  // 16*esc — and the price is already in the width, because rec_selo_imdb anchors from the
  // left and only returns the measurement after drawing.
  float livre = largura - (seloLarg > 0 ? seloLarg + 16.0f * esc : 0.0f);
  if (livre < 40.0f) livre = 40.0f;   // the text always gets a minimum lane

  float base = r.y + r.h - 30*esc;
  int serie = !strcmp(ci->tipo, "series") && ci->temporada > 0 && ci->episodio > 0;
  if (serie && ci->nomeEpisodio[0]) {
    TxtLinha ep = txt_linha_corta(TXT_COND_CW_META, ci->nomeEpisodio, 230, 232, 238, 255, livre);
    base -= ep.h;
    txt_desenhar_alpha(ep, r.x + pad, base, 1);
    base -= 4*esc;
  }
  if (seloLarg > 0)
    badge_imdb(r.x + r.w - pad - seloLarg, base - BADGE_H, ci->nota, 0, 1.0f);
  TxtLinha titulo = txt_linha_corta(TXT_COND_CW_TITULO, ci->titulo, 247, 248, 250, 255, livre);
  base -= titulo.h;
  txt_desenhar_alpha(titulo, r.x + pad, base, 1);
  if (serie) {
    // No abbreviation "S1:E2": whoever sees the card does not know what S and E mean.
    // They are two ready keys from the table ("Temporada %d", "Episodio %d")
    // composed here — in English it comes out "Season 1 · Episode 2".
    char tmpT[24], tmpE[24], te[64];
    snprintf(tmpT, sizeof tmpT, i18n("Temporada %d"), ci->temporada);
    snprintf(tmpE, sizeof tmpE, i18n("Episódio %d"), ci->episodio);
    snprintf(te, sizeof te, "%s · %s", tmpT, tmpE);
    TxtLinha ep = txt_linha(TXT_COND_CW_META, te, 230, 232, 238, 255);
    txt_desenhar_alpha(ep, r.x + pad, base - ep.h - 4*esc, 1);
  }

  // Thin line, inset from the frame. The empty part does not become a gray strip.
  if (ci->progresso > 0) {
    float h = NV_CW_BAR_H * esc;
    float preenchido = largura * anim_clamp(ci->progresso / 100.f, 0, 1);
    if (preenchido < h) preenchido = h;
    GfxRect barra = {r.x + pad, r.y + r.h - NV_CW_BAR_BOTTOM*esc - h, preenchido, h};
    gfx_cor(barra, .5f, .96f, .965f, .98f, .98f);
  }
  }
}
