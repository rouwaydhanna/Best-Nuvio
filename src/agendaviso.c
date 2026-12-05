#include "agendaviso.h"
#include "agenda.h"
#include "agendaui.h"
#include "gfx.h"
#include "botoes.h"
#include "text.h"
#include "tex_cache.h"
#include "anim.h"
#include "layout.h"
#include "ajustes.h"
#include "idioma.h"
#include <stdio.h>
#include <string.h>

// Measurements of the update card, which is this one's sibling: same width, same
// entrance, same footer. Two cards with different geometry on the same home
// read as two apps.
#define AV_MAX      4
#define AV_W      820.0f
#define AV_PAD     48.0f
#define AV_LINHA  118.0f
// THE EPISODE SYNOPSIS, when the cache has it. It came in with the Agenda timeline, with the same
// argument: it was already inside the /tv/<id> that agenda.c downloads and was
// being thrown away. Here it matters more than there — this card appears only once per
// episode and the question it left unanswered was "premiered what, about what".
// Two lines: a third is text nobody reads on a card that
// closes with an OK.
#define AV_SIN_LD   30.0f
#define AV_SIN_H   (AV_SIN_LD * 2.0f + 6.0f)
#define AV_CARTAZ  72.0f
// HEADER HEIGHT, and it is ONE constant used in both places — the
// card height and the top of the first row. They were separate (208 in the
// drawing, 208 in the calculation) and the alarm clock, by pushing the title down,
// made the supporting sentence land on top of the first poster. One constant only.
#define AV_CAB    292.0f
#define AV_ABRIR_MS  230.0f
#define AV_FECHAR_MS 150.0f

static int   aberto;
static float entrada;
static AgItem itens[AV_MAX];
static int    n;

static float alturaItem(int i) {
  return AV_LINHA + (itens[i].sinopse[0] ? AV_SIN_H : 0.0f);
}

static float alturaCartao(void) {
  float h = AV_CAB + 108.0f;
  int i;
  for (i = 0; i < n; i++) h += alturaItem(i);
  return h;
}

void agendaviso_mostrar_se_houver(void) {
  const AgItem *devidos[AV_MAX];
  int q, i;
  if (aberto) return;
  agenda_iniciar();
  agenda_montar();
  q = agenda_devidos(devidos, AV_MAX);
  if (q <= 0) return;
  for (i = 0; i < q; i++) itens[i] = *devidos[i];
  n = q;
  aberto = 1;
}

int agendaviso_aberto(void) { return aberto; }

// Closing MARKS, and that is why closing is the only way out. The mark is per episode: if
// TMDB announces another date for the same series, agenda_registrar resets
// the notified flag and the card comes back — once, for the new episode.
static void fechar(void) {
  int i;
  for (i = 0; i < n; i++) agenda_marcar_avisado(itens[i].imdb);
  aberto = 0;
}

void agendaviso_evento(const SDL_Event *e) {
  SDL_Keycode k;
  if (!aberto || e->type != SDL_KEYDOWN) return;
  k = e->key.keysym.sym;
  if (k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE ||
      k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) fechar();
}

void agendaviso_atualizar(float dt, Uint32 agora) {
  (void)agora;
  if (!aberto && entrada < 0.002f) { entrada = 0.0f; return; }
  entrada = anim_rampa(entrada, aberto ? 1.0f : 0.0f, dt,
                       aberto ? AV_ABRIR_MS : AV_FECHAR_MS);
}

void agendaviso_desenhar(Uint32 agora) {
  float a = anim_suave(entrada), dy, x, y, h;
  int i;
  if (entrada < 0.002f) return;

  h = alturaCartao();
  dy = (1.0f - a) * 36.0f;
  x = (NV_TELA_W - AV_W) * 0.5f;
  y = (NV_TELA_H - h) * 0.5f + dy;

  gfx_cor((GfxRect){ 0, 0, NV_TELA_W, NV_TELA_H }, 0.0f, 0, 0, 0, 0.72f * entrada);
  { GfxRect c = { x, y, AV_W, h };
    // FLOATING CARD in the "new look" (menu.c, 21/09/2026): the gfx_cor radius
    // is a FRACTION OF THE SHORTER SIDE — 28 px over it —, translucent background and ONE
    // diffuse light in the accent colour entering from the top-left corner, pinned
    // to the card's corners (GFX_LUZ; with the scissor the corner came out square).
    float ar, ag, ab, menor = h < AV_W ? h : AV_W;
    ajustes_acento(&ar, &ag, &ab);
    gfx_cor(c, 28.0f / menor, 0.055f, 0.058f, 0.068f, 0.94f * a);
    gfx_luz_canto(c, 28.0f / menor, AV_W * 0.05f, -AV_W * 0.15f, AV_W * 0.5f, ar, ag, ab, 0.22f * a);
    gfx_recorte(x, y, AV_W, h); }

  { float tx = x + AV_PAD, ty = y + 44.0f;
    // THE ALARM CLOCK opens the card, with the same drawing and the same animation as the
    // Agenda screen and the hero button: it is by it that the owner recognises which
    // card this is before reading a word.
    // GREEN, as everywhere this app talks about a reminder that is ON — and this
    // card only exists because a reminder was on. On the dark surface of the
    // card the full emerald is used; see agendaui_cor_lembrete.
    { GfxRect ic = { tx, ty, 56.0f, 56.0f };
      float cr, cg, cb;
      agendaui_cor_lembrete(1, 0, &cr, &cg, &cb);
      agendaui_despertador(ic, 1, cr, cg, cb, a, agora, 0); }
    { TxtLinha t = txt_linha(TXT_CAPTION2, i18n("LEMBRETE"), 150, 154, 165, 255);
      txt_desenhar_alpha(t, tx + 74.0f, ty + 12.0f, a * 0.92f); }
    ty += 74.0f;
    { const char *tit = n == 1 ? i18n("Estreou hoje") : i18n("Estrearam hoje");
      TxtLinha t = txt_linha(TXT_TITULO1, tit, 246, 247, 252, 255);
      txt_desenhar_alpha(t, tx, ty, a); ty += (float)t.h + 8.0f; }
    // THE SENTENCE THAT TELLS THE TRUTH ABOUT THE MECHANISM. Without it the card could be
    // read as "the TV notified me", and the TV notified nothing: it appeared because the
    // app was opened. Saying so once, in the place where the doubt arises.
    { TxtLinha t = txt_linha(TXT_CAPTION,
        i18n("Você pediu para ser lembrado destes episódios."),
        176, 180, 190, 255);
      txt_desenhar_alpha(t, tx, ty, a * 0.9f); }

    ty = y + AV_CAB;
    for (i = 0; i < n; i++) {
      const AgItem *it = &itens[i];
      GfxRect cz = { tx, ty + (AV_LINHA - AV_CARTAZ * 1.5f) * 0.5f,
                     AV_CARTAZ, AV_CARTAZ * 1.5f };
      GLuint tex = it->poster[0] ? tex_obter_larg(it->poster, AV_CARTAZ) : 0;
      float px = tx + AV_CARTAZ + 24.0f;
      char linha[220];
      if (tex) {
        gfx_tex_aspect_atual = 1.0f / 1.5f;
        gfx_rect(cz, tex, GFX_CARD, 0, 0, 0, 0.14f, 0, 0, 0, a);
      } else gfx_cor(cz, 0.14f, 0.18f, 0.19f, 0.21f, a);
      { TxtLinha t = txt_linha_corta(TXT_HEADLINE,
          it->titulo[0] ? it->titulo : i18n("Série"), 246, 247, 252, 255,
          AV_W - (px - x) - AV_PAD);
        txt_desenhar_alpha(t, px, ty + 26.0f, a); }
      linha[0] = 0;
      if (it->temporada > 0 && it->episodio > 0) {
        if (it->nomeEp[0])
          snprintf(linha, sizeof linha, i18n("T%dE%d · %s"),
                   it->temporada, it->episodio, it->nomeEp);
        else
          snprintf(linha, sizeof linha, i18n("T%dE%d"), it->temporada, it->episodio);
      }
      if (linha[0]) {
        float ar, ag, ab;
        ajustes_acento(&ar, &ag, &ab);
        TxtLinha t = txt_linha_corta(TXT_CAPTION, linha,
                                     (int)(ar * 255.0f + 0.5f),
                                     (int)(ag * 255.0f + 0.5f),
                                     (int)(ab * 255.0f + 0.5f), 255,
                                     AV_W - (px - x) - AV_PAD);
        txt_desenhar_alpha(t, px, ty + 68.0f, a);
      }
      // The synopsis starts ALIGNED WITH THE TITLE, and not under the poster: the poster is
      // a column of its own, and text running beneath it undoes the only
      // structure this card has.
      if (it->sinopse[0])
        agendaui_sinopse(TXT_CAPTION, it->sinopse, px, ty + AV_LINHA - 8.0f,
                         AV_W - (px - x) - AV_PAD, AV_SIN_LD, 2,
                         168, 172, 182, a * 0.92f);
      ty += alturaItem(i);
    }

    // A single button, always in focus: there is no choice to make here. A light pill
    // with dark text, this app's modal vocabulary.
    // THE TABLE PILL (botoes.h), primary and in focus: 72 px, accent colour,
    // rule ink and diffuse glow.
    { const char *rot = i18n("Entendi");
      GfxRect b = { tx, y + h - 32.0f - BOTAO_H_PRIMARIO, botao_largura(rot, NULL, 1), BOTAO_H_PRIMARIO };
      botao_pilula(b, rot, NULL, 1.0f, 1, 0, a); }
    { TxtLinha t = txt_linha(TXT_CAPTION2, i18n("Ver tudo em Agenda"),
                             150, 154, 165, 255);
      txt_desenhar_alpha(t, x + AV_W - AV_PAD - (float)t.w, y + h - 72.0f,
                         a * 0.85f); } }
  gfx_sem_recorte();
}
