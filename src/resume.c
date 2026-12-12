#include "resume.h"
#include "settings.h"
#include "lang.h"
#include "layout.h"
#include "recommend.h"
#include "badges.h"
#include "imdb_ep.h"
#include "text.h"
#include "anim.h"
#include "next.h"
#include "trakt.h"
#include "simkl.h"
#include "cw_order.h"
#include <stdio.h>
#include <string.h>
#include <time.h>

void resume_draw(const CatItem *ci, GfxRect r, float radius) {
  if (!ci) return;

  {
  float esc = r.w / NV_HIGHLIGHT_W;
  float pad = NV_CW_PAD * esc, width = r.w - pad * 2;
  // A mascara do veu precisa coincidir com a da arte e do anel de foco.
  // Um raio fixo deixava o preto vazar nos quatro cantos arredondados.
  gfx_rect(r, 0, GFX_VEIL, 0, 0, 0, radius, 0, 0, 0, .85f);

  // Um retangulo compacto, nao uma pilula. Nunca inventar status de estreia.
  if (ci->remainingMin > 0 || ci->posSec > 0 ||
      (ci->progress == 0 && ci->resumeFollowing)) {
    char badge[48];
    int h = ci->remainingMin / 60, m = ci->remainingMin % 60;
    // "A SEGUIR" e nao "53min Restantes": o item de progresso 0 e o proximo
    // episodio de uma serie cujo ultimo terminou (issue #66) — ninguem
    // comecou a ve-lo, entao "restantes" seria mentira.
    // O "a seguir" que AINDA NAO FOI AO AR (issue #127) diz quando estreia:
    // "A seguir" nele prometia um episodio que nao ha como tocar. Quem e
    // futuro e a decisao unica da montagem (cwo_e_future), a mesma que o poe
    // em "Proximos episodios".
    char when[32];
    if (ci->progress == 0 && cwo_e_future(ci->imdb) &&
        cwo_data_short(cwo_premiere(ci->imdb), (long long)time(NULL) * 1000LL,
                       settings_lang_english(), 0, when, sizeof when))
      snprintf(badge, sizeof badge, i18n("Airs %s"), when);
    else if (ci->progress == 0 && ci->resumeFollowing)
      snprintf(badge, sizeof badge, "%s", i18n("Up next"));
    else if (ci->posSec > 0 && ci->remainingMin <= 0)
      snprintf(badge, sizeof badge, "%d:%02d %s", (int)ci->posSec / 60,
               (int)ci->posSec % 60,
               !settings_lang_english() ? "assistidos" : "watched");
    else if (h && m) snprintf(badge, sizeof badge, i18n("%dh %dmin left"), h, m);
    else if (h) snprintf(badge, sizeof badge, i18n("%dh left"), h);
    else snprintf(badge, sizeof badge, i18n("%dmin left"), m);
    // O selo usa Roboto Condensed 500/20, com fundo escuro compacto. O badge
    // generico usa Caption2 400/21 e espacamento diferente do card original.
    TxtLine label2 = txt_line(TXT_COND_CW_BADGE, badge, 240, 240, 240, 255);
    float bw = label2.w + NV_CW_BADGE_PAD_X * 2.0f * esc;
    float bh = label2.h + NV_CW_BADGE_PAD_Y * 2.0f * esc;
    if (bw <= width) {
      GfxRect box = {r.x + r.w - pad - bw, r.y + pad, bw, bh};
      float corner = NV_CW_BADGE_RADIUS * esc / (bw < bh ? bw : bh);
      gfx_color(box, corner, 0.075f, 0.075f, 0.075f, 0.88f);
      txt_draw_alpha(label2, box.x + (bw - label2.w) * 0.5f,
                        box.y + (bh - label2.h) * 0.5f, 1.0f);
    }
  }

  // O selo do IMDb, no CANTO INFERIOR DIREITO (issue #87): o card ja tinha a
  // nota no CatItem — quem nao a lia era o enfeite do Trakt — e a fileira e o
  // unico lugar da home onde ela nao aparecia. O desenho e o mesmo selo da
  // aba Salvos (rec_badge_imdb), pela base da linha do titulo e com o mesmo
  // `pad` lateral do badge de "restam". A largura dele e medida ANTES do
  // texto e sai da pista das linhas, que encurtam em vez de passar por baixo.
  float badgeLarg = 0.0f, badgeEpLarg = 0.0f;
  int ratingShow = 0, ratingEp = 0;
  char tag[24] = "";
  if (settings_ratings_home() && badge_imdb_visible()) {
    ratingShow = imdb_ep_rating_item(ci);
    if (ratingShow > 0) badgeLarg = badge_imdb_width(ratingShow);
    // The EPISODE's IMDb rating stacked above the show's (Roro, 2026-12-06:
    // "it would be nice to also see the highlighted episode's imdb score").
    if (!strcmp(ci->kind, "series") && ci->season > 0 && ci->episode2 > 0) {
      ratingEp = imdb_ep_rating(ci->imdb, ci->season, ci->episode2);
      badge_imdb_ep_tag(tag, sizeof tag, ci->season, ci->episode2);
      if (ratingEp > 0) badgeEpLarg = badge_imdb_ep_width(tag, ratingEp);
    }
    // An EPISODE card shows only the episode's rating (Roro, 2026-12-06); the
    // show's stays on the hero above. The show's comes back only while the
    // episode has none.
    if (badgeEpLarg > 0) { ratingShow = 0; badgeLarg = 0.0f; }
  }
  if (badgeEpLarg > badgeLarg) badgeLarg = badgeEpLarg;
  // Quando o selo existe as linhas de texto perdem badgeLarg + uma folga de
  // 16*esc — e o preco ja sai na largura, porque rec_badge_imdb ancora pela
  // esquerda e so devolve a medida depois de desenhar.
  float free_ = width - (badgeLarg > 0 ? badgeLarg + 16.0f * esc : 0.0f);
  if (free_ < 40.0f) free_ = 40.0f;   // texto sempre ganha um minimo de pista

  float base = r.y + r.h - 30*esc;
  int series2 = !strcmp(ci->kind, "series") && ci->season > 0 && ci->episode2 > 0;
  if (series2 && ci->nameEpisode[0]) {
    TxtLine ep = txt_line_cut(TXT_COND_CW_META, ci->nameEpisode, 230, 232, 238, 255, free_);
    base -= ep.h;
    txt_draw_alpha(ep, r.x + pad, base, 1);
    base -= 4*esc;
  }
  { float yb = base - BADGE_H;
    if (ratingShow > 0 && badge_imdb_width(ratingShow) > 0) {
      float w = badge_imdb_width(ratingShow);
      badge_imdb(r.x + r.w - pad - w, yb, ratingShow, 0, 1.0f);
      yb -= BADGE_H + 6.0f * esc;
    }
    if (badgeEpLarg > 0)
      badge_imdb_ep(r.x + r.w - pad - badgeEpLarg, yb, tag, ratingEp, 0, 1.0f); }
  TxtLine title_text = txt_line_cut(TXT_COND_CW_TITLE, ci->title_text, 247, 248, 250, 255, free_);
  base -= title_text.h;
  txt_draw_alpha(title_text, r.x + pad, base, 1);
  if (series2) {
    // Sem sigla "T1:E2": quem ve o card nao sabe o que T e E querem dizer.
    // Sao duas chaves prontas da tabela ("Temporada %d", "Episodio %d")
    // compostas aqui — em ingles sai "Season 1 · Episode 2".
    char tmpT[24], tmpE[24], te[64];
    snprintf(tmpT, sizeof tmpT, i18n("Season %d"), ci->season);
    snprintf(tmpE, sizeof tmpE, i18n("Episode %d"), ci->episode2);
    snprintf(te, sizeof te, "%s · %s", tmpT, tmpE);
    TxtLine ep = txt_line(TXT_COND_CW_META, te, 230, 232, 238, 255);
    txt_draw_alpha(ep, r.x + pad, base - ep.h - 4*esc, 1);
  }

  // Linha fina, recuada da moldura. A parte vazia nao vira uma faixa cinza.
  if (ci->progress > 0) {
    float h = NV_CW_BAR_H * esc;
    float filled = width * anim_clamp(ci->progress / 100.f, 0, 1);
    if (filled < h) filled = h;
    GfxRect bar = {r.x + pad, r.y + r.h - NV_CW_BAR_BOTTOM*esc - h, filled, h};
    gfx_color(bar, .5f, .96f, .965f, .98f, .98f);
  }
  }
}
