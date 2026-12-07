// "New episode" tag on Home posters. See novoep.h.
#include "novoep.h"
#include "agenda.h"
#include "vistoep.h"
#include "trakt.h"
#include "gfx.h"
#include "text.h"
#include "layout.h"
#include "idioma.h"
#include <string.h>
#include <stdio.h>

#define NE_MAX   160
#define NE_VIDA  30000u   // ms a memo entry is trusted
#define NE_FADE  260.0f   // ms, same as the screen crossfade
#define NE_H     26.0f
#define NE_PADX  10.0f

typedef struct {
  char id[24];
  int  tem;
  Uint32 quando;    // when it was computed
  Uint32 desde;     // when `tem` became 1 (fade-in)
} NeMemo;

static NeMemo memo[NE_MAX];
static int nMemo, proxSub;
static int versaoAgenda = -1, nVistos = -1;

int novoep_regra(int segue, int temEp, int visto, int mapaPronto) {
  if (!segue || !temEp || !mapaPronto) return 0;
  return visto != 1;
}

static int ehSerie(const CatItem *ci) {
  return ci && (!strcmp(ci->tipo, "series") || ci->nTemporadas > 0);
}

static void idSerie(const CatItem *ci, char *dst, size_t tam) {
  const char *s = cat_id_fonte(ci);
  size_t i = 0;
  while (s[i] && s[i] != ':' && i + 1 < tam) { dst[i] = s[i]; i++; }
  dst[i] = 0;
}

static int calcular(const CatItem *ci, const char *id) {
  int t = 0, e = 0, temEp, segue, visto, pronto;
  temEp = agenda_ep_recente(id, NV_NOVOEP_DIAS, &t, &e);
  if (!temEp) return 0;
  segue = ci->naLista || vistoep_contar(id) > 0 || agenda_lembrete(id);
  pronto = !trakt_ativo() || vistoep_n() > 0;
  visto = vistoep_estado(id, t, e);
  return novoep_regra(segue, temEp, visto, pronto);
}

int novoep_tem(const CatItem *ci) {
  char id[24];
  Uint32 agora;
  int i, v, nv;
  if (!ehSerie(ci)) return 0;
  idSerie(ci, id, sizeof id);
  if (strncmp(id, "tt", 2)) return 0;
  agora = SDL_GetTicks();
  // Anything that can change the answer empties the memo: the agenda got new
  // data, or the watched map changed (a sync, or the person marked an episode).
  v = agenda_versao(); nv = vistoep_n();
  if (v != versaoAgenda || nv != nVistos) {
    for (i = 0; i < nMemo; i++) memo[i].quando = 0;
    versaoAgenda = v; nVistos = nv;
  }
  for (i = 0; i < nMemo; i++) {
    if (strcmp(memo[i].id, id)) continue;
    if (!memo[i].quando || agora - memo[i].quando > NE_VIDA) {
      int tem = calcular(ci, id);
      if (tem && !memo[i].tem) memo[i].desde = agora;
      memo[i].tem = tem; memo[i].quando = agora ? agora : 1;
    }
    return memo[i].tem;
  }
  { NeMemo *m = nMemo < NE_MAX ? &memo[nMemo++] : &memo[(proxSub++) % NE_MAX];
    snprintf(m->id, sizeof m->id, "%s", id);
    m->tem = calcular(ci, id);
    m->quando = agora ? agora : 1;
    m->desde = agora;
    return m->tem; }
}

static float fadeDe(const CatItem *ci) {
  char id[24];
  int i;
  idSerie(ci, id, sizeof id);
  for (i = 0; i < nMemo; i++)
    if (!strcmp(memo[i].id, id)) {
      float f = (float)(SDL_GetTicks() - memo[i].desde) / NE_FADE;
      return f < 0.0f ? 0.0f : f > 1.0f ? 1.0f : f;
    }
  return 1.0f;
}

void novoep_desenhar(const CatItem *ci, float x, float y, float w, float h, float alfa) {
  TxtLinha l;
  float pw, px, py;
  if (alfa <= 0.004f || !novoep_tem(ci)) return;
  alfa *= fadeDe(ci);
  if (alfa <= 0.004f) return;
  l = txt_linha(TXT_COND_MINI, i18n("Episódio novo"), 255, 255, 255, 255);
  pw = (float)l.w + NE_PADX * 2.0f;
  if (pw > w - 16.0f) return;
  px = x + (w - pw) * 0.5f;
  py = y + h - NE_H - 12.0f;
  gfx_cor((GfxRect){ px, py + 2.0f, pw, NE_H }, NV_RAIO_PILL, 0, 0, 0, 0.35f * alfa);
  gfx_cor((GfxRect){ px, py, pw, NE_H }, NV_RAIO_PILL, 229 / 255.0f, 9 / 255.0f, 20 / 255.0f, 0.95f * alfa);
  txt_desenhar_alpha(l, px + NE_PADX, py + (NE_H - (float)l.h) * 0.5f, alfa);
}
