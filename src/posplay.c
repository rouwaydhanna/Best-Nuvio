#include "posplay.h"
#include "intro.h"
#include "idioma.h"
#include "catalogo.h"
#include "extras.h"
#include "gfx.h"
#include "text.h"
#include "tex_cache.h"
#include "layout.h"
#include "anim.h"
#include "ajustes.h"
#include "detail.h"
#include "descoberta.h"
#include "video.h"
#include "player.h"
#include "sono.h"
#include <stdio.h>
#include <string.h>

// Constants from web 1.0.6 (postPlayRecommendationController), not chosen
// here: 90% for a movie, 5 s final countdown.
// Inset for a movie WITHOUT chapters. Proportional, with floor and ceiling: see
// the note in posplay_atualizar. It is recorded that the web uses 90% so it
// doesn't look like the number got lost — 90% of 105 min is ten minutes before
// the end.
#define PP_FILME_FRAC     0.045
#define PP_FILME_MIN_S    150.0
#define PP_FILME_MAX_S    330.0
#define PP_CONTAGEM_S     5
// Guards from #115 ("More like this appears too early — at the start of the
// movie"). See posplay_regra_filme.
#define PP_FILME_METADE   0.5     // never before half the duration
#define PP_CRED_MIN_FRAC  0.75    // a marker before this is not an end credit
#define PP_DUR_ESTAVEL_S  8.0     // duracao parada ha tanto tempo, no minimo

// Posters of the related titles, at the size of the "Ver tudo" (See all) grid.
#define PP_CARD_W  212.0f
#define PP_CARD_H  318.0f
#define PP_GAP      24.0f
#define PP_MAX       5
#define PP_PAD      32.0f
#define PP_ROTULO_H 44.0f
// Next episode card, in the mold of the one in episodios.c (thumb 184x130),
// enlarged for the distance of someone lying on the couch.
#define PP_EP_W     980.0f
#define PP_EP_H     260.0f
#define PP_EP_PAD    18.0f
#define PP_EP_THUMB_W 320.0f
#define PP_EP_RAIO    24.0f
// STEP between lines, not gap: txt_bloco puts line i at y + i*leading.
#define PP_LD_SIN     28.0f

static void corFocoPosplay(float *r, float *g, float *b) {
  float ar, ag, ab, lum, k = 0.74f;
  ajustes_acento(&ar, &ag, &ab);
  lum = 0.2126f * ar + 0.7152f * ag + 0.0722f * ab;
  if (lum > 0.88f) k = 0.88f;
  *r = 0.055f + (ar - 0.055f) * k;
  *g = 0.058f + (ag - 0.058f) * k;
  *b = 0.068f + (ab - 0.068f) * k;
}

static int    visivel, serie, idx = -1, foco;
// STABLE DURATION. The player passes whatever it has: the metadata's
// duration, the 114 min fallback and, as soon as the pipeline answers, its
// own — and in the first instant the pipeline may report a small, provisional
// duration (the file still arriving — hypothesis of the 10/09 fix, not
// measured here). With a duration of 30 s, the half and the end of the movie
// arrive at 15 s, and the series' 2 min rule applies right away. Deciding only
// after the duration stays STILL for PP_DUR_ESTAVEL_S takes that instant out
// of play without delaying the real end.
static double durVista;
static double durEstavel;

// DISMISSED STICKS. Without this, Back closed the panel and the next frame
// reopened it right away, because the condition to appear (passing 90% of the
// movie) stays true until the end — it was the "can't get out, breaks
// everything" the owner saw. It only applies again when playback LEAVES the
// zone, or when the player opens another title.
static int    dispensado;
static int    pergunta;              // "Still watching?" instead of a countdown
static float  anim;
static Uint32 fecharEm;              // 0 = sem contagem
static int    pedT, pedE, pedTitulo = -1;
static int    proxT, proxE;          // proximo episodio, quando ha
static char   proxNome[120];

int posplay_visivel(void) { return visivel; }

// LEAVING THE SCREEN PRESERVING THE CHOICE, and the difference from
// posplay_fechar is the whole of issue #14.
//
// posplay_fechar zeroes pedT/pedE/pedTitulo, and that is right in its case:
// the player opened another title and the previous one's request no longer
// counts. But the key handlers ARMED the request and called posplay_fechar on
// the next line, which erased the freshly armed request.
// posplay_pediu_episodio never returned anything, and the OK on the next
// episode card NEVER worked, on any platform. The id fix from v1.0.10 (app.c,
// the `strcspn` on the composite `ci->imdb`) sits downstream of this gate:
// correct code that never ran, which explains the report that "the 1.0.10 fix
// didn't solve it".
//
// `dispensado` comes along and is not a detail. Without it the condition to
// appear (janelaSerie) stays true and the panel comes back on the next frame —
// in the report's video the card doesn't even go away after the OK, which was
// this second defect added to the first.
static void esconder(void) { visivel = 0; fecharEm = 0; foco = 0; dispensado = 1; pergunta = 0; }

void posplay_fechar(void) {
  visivel = 0; fecharEm = 0; foco = 0;
  durVista = 0.0; durEstavel = 0.0;   // new title: the duration starts over
  pedT = pedE = 0; pedTitulo = -1;
  dispensado = 0;   // new title: the previous one's dismissal no longer counts
}

int posplay_pediu_episodio(int *t, int *e) {
  if (!pedT) return 0;
  if (t) *t = pedT;
  if (e) *e = pedE;
  pedT = pedE = 0;
  return 1;
}
int posplay_pediu_titulo(void) { int v = pedTitulo; pedTitulo = -1; return v; }

// Opening ON REQUEST, via the player's button. It exists because dismissing
// started to stick: without a way back, whoever pressed Back once would no
// longer see the related titles on that movie. It clears the dismissal on
// purpose — the explicit request outweighs the earlier refusal.
int posplay_abrir_relacionados(int idxCatalogo) {
  if (extras_n_relacionados() <= 0) return 0;
  idx = idxCatalogo;
  serie = 0;
  foco = 0;
  fecharEm = 0;
  dispensado = 0;
  visivel = 1;
  return 1;
}

// The episode FOLLOWING the one that is playing, in the single list (already
// sorted by season and episode). Returns 0 when the one playing is the last.
static int acharProximo(int idxItem, int t, int e) {
  int n = cat_n_episodios(idxItem), i;
  for (i = 0; i < n; i++) {
    const CatEp *ep = cat_episodio(idxItem, i);
    if (!ep || ep->temporada != t || ep->episodio != e) continue;
    { const CatEp *px = cat_episodio(idxItem, i + 1);
      if (!px) return 0;
      proxT = px->temporada; proxE = px->episodio;
      snprintf(proxNome, sizeof proxNome, "%s", px->nome);
      return 1; }
  }
  return 0;
}

// Credits marker that the MOVIE accepts. See posplay_regra_filme.
static int credAceito(double durSeg, double cred) {
  return cred > 1.0 && cred >= durSeg * PP_CRED_MIN_FRAC && cred < durSeg;
}

// THE MOVIE RULE, stateless (the test calls it directly).
//
// #115, Owlphibia29: "More like this appears too early — at the start of the
// movie". The estimate without a marker no longer came up at second zero (cap
// of half the window, 10/09), but the MARKER passed with no check at all:
// `posSeg >= creditos` was enough. And both markers can point to the start of
// the movie:
//   - Matroska chapter: mkv_creditos_nomeados matched the FIRST name with
//     "credit", and "Opening Credits" at 90 s is an ordinary chapter in remuxes;
//   - TheIntroDB: third-party data, and intro_creditos_seg returned the FIRST
//     credits segment (a movie may have an opening one and the final one).
// With either one, the panel came up at 90 s into the movie. The next episode
// card has had sanity for this since #34 (credJanela, in player.c); the movie
// one never did.
//
// Now, in order:
//   1. NEVER BEFORE HALF of the duration — holds for marker and estimate.
//   2. A marker only counts in the LAST QUARTER (same rule video_creditos
//      already uses for the unnamed chapter). Outside it, it is refused and
//      falls back to the estimate, instead of silencing the panel forever.
//   3. An accepted marker rules, and only it (before it, the estimate doesn't
//      come up).
//   4. Without a marker, the usual proportional estimate.
int posplay_regra_filme(double posSeg, double durSeg, double creditosSeg) {
  double janela, resta;
  if (durSeg <= 1.0) return 0;
  if (posSeg < durSeg * PP_FILME_METADE) return 0;
  if (credAceito(durSeg, creditosSeg)) return posSeg >= creditosSeg;
  // MOVIE WITHOUT CHAPTERS — which is the common case, because MANY sources are
  // MP4 and not Matroska. MEASURED in the TV's log: "mkv: fonte e MP4, sonda
  // dispensada" (source is MP4, probe skipped). Chapters only exist in MKV; in
  // an MP4 there is nothing to read and no marker.
  //
  // Without a marker, all that's left is to estimate, and the estimate is
  // PROPORTIONAL to the duration. Fixing minutes is wrong at both extremes: 3
  // min comes up with the credits already rolling in a long movie (the
  // complaint) and 8 min steals the ending of a short one. Credits tend to be
  // near 4.5% of the movie, with a floor and ceiling for the cases that fall
  // outside the rule.
  janela = durSeg * PP_FILME_FRAC;
  if (janela < PP_FILME_MIN_S) janela = PP_FILME_MIN_S;
  if (janela > PP_FILME_MAX_S) janela = PP_FILME_MAX_S;
  // THE WINDOW NEVER EXCEEDS HALF THE MOVIE, and this ceiling comes last — on
  // purpose, after the floor, otherwise the floor undoes it.
  //
  // Without it the 150 s floor became the rule on anything shorter than that:
  // `resta` starts out equal to the whole duration, so at second ZERO it was
  // already `resta <= janela` and the panel came up along with the movie.
  if (janela > durSeg * 0.5) janela = durSeg * 0.5;
  resta = durSeg - posSeg;
  return resta > 0.0 && resta <= janela;
}

void posplay_atualizar(float dt, Uint32 agora, double posSeg, double durSeg,
                       int ehSerie, int idxCatalogo, int janelaSerie) {
  int deveAparecer = 0;
  // TWO MARKER SOURCES, in this order and for this reason: the Matroska chapter
  // comes from the very file that is playing, so it describes this copy;
  // TheIntroDB describes the RELEASE, and a copy with a different opening or
  // with an ad in front comes out shifted. When the file speaks, it wins.
  //
  // The second covers the case that previously only had an estimate: a movie in
  // MP4, which has no chapters at all to read.
  double creditosSeg = video_creditos();
  if (creditosSeg <= 1.0) creditosSeg = intro_creditos_seg();
  anim = anim_mola(anim, visivel ? 1.0f : 0.0f, dt, NV_MOLA_TELA);
  if (durSeg - durVista > 2.0 || durVista - durSeg > 2.0) {
    durVista = durSeg;
    durEstavel = 0.0;
  } else {
    durEstavel += dt;
  }
  if (durSeg <= 1.0) return;

  if (ehSerie) {
    // THE WINDOW is decided by the player: it is the only one that knows whether
    // the credits started (intro_ativo/INTRO_CREDITOS) beyond the final two
    // minutes. It was the same condition the old "Próximo episódio" box used,
    // and starting to use it here is what allowed deleting that box — there
    // were TWO next episode interfaces on the same screen, one ugly and one new.
    //
    // THE COUNTDOWN is still the web's: only in the final 5 s. Appearing early
    // is useful; starting to count early would take the end of the episode away
    // from the owner.
    deveAparecer = janelaSerie && durEstavel >= PP_DUR_ESTAVEL_S;
  } else {
    // MOVIE: the whole rule lives in posplay_regra_filme, right above, which the
    // test calls without a player or network. Here only the STABLE DURATION
    // enters — see durEstavel.
    deveAparecer = durEstavel >= PP_DUR_ESTAVEL_S &&
                   posplay_regra_filme(posSeg, durSeg, creditosSeg);
  }

  // Left the zone (the owner rewound the movie): the dismissal expires and the
  // panel can come up again when they reach the end once more.
  if (!deveAparecer) dispensado = 0;

  if (deveAparecer && !visivel && !dispensado) {
    if (!ehSerie)
      printf("[posplay] relacionados em %.0fs de %.0fs (%s)\n", posSeg, durSeg,
             credAceito(durSeg, creditosSeg) ? "marcador de creditos"
             : creditosSeg > 1.0 ? "estimativa, marcador recusado"
             : "estimativa, sem marcador");
    idx = idxCatalogo;
    serie = ehSerie;
    foco = 0;
    proxT = proxE = 0; proxNome[0] = 0;
    if (serie) {
      int t = 0, e = 0;
      const CatItem *ci = cat_item(idx);
      // WHICH EPISODE IS PLAYING: ask the PLAYER, not the catalog item.
      //
      // MEASURED ON THE TV, and only found because of that: playing Silo S2E8,
      // the panel offered S2E7 and the log confirmed ("automatico (verificado):
      // Silo S02 E07"). The item still pointed to S2E6 — that is how the series
      // came in, through the "Continuar assistindo" (Continue watching) row —
      // and nothing moves it when playback starts via the title page's button.
      // "The next after E6" is E7, and that was literally what the code asked
      // for.
      //
      // The player's epT/epE are the only source that follows the actual
      // playback: player_definir_episodio writes them on every path that opens
      // an episode. The item remains as a fallback for the case where the
      // player has no episode at all (swapped idx, incomplete data).
      player_episodio_atual(&t, &e);
      if (!(t > 0 && e > 0) && ci) { t = ci->temporada; e = ci->episodio; }
      if (t > 0 && e > 0 && acharProximo(idx, t, e)) {
        fecharEm = 0;            // the countdown only enters in the final seconds
        visivel = 1;
      }
      // No next episode (end of the series): nothing appears. Showing an empty
      // panel on the last episode would be worse than showing nothing.
    } else if (extras_n_relacionados() > 0) {
      fecharEm = 0;              // a movie has no countdown: the owner chooses
      visivel = 1;
    }
  }

  // FINAL COUNTDOWN, the 5 s that posplay.h documents
  // (the web's POST_PLAY_RECOMMENDATION_FINAL_COUNTDOWN_SECONDS). The header
  // "A seguir em %d s" (Next in %d s), the PP_CONTAGEM_S constant and the block
  // right below that consumes `fecharEm` had been here since this file's first
  // commit; the only line that ARMS the clock was missing. The panel stayed on
  // "A seguir" forever and nothing played by itself — in issue #14's video that
  // is what you see.
  //
  // AFTER the block that opens the panel, and not before: in the frame where
  // the panel comes up, `visivel` only becomes 1 up there. Arming before would
  // leave the first frame out, and if it is already one of the final seconds the
  // clock never arms — that is how this test failed the first time.
  //
  // It counts what REALLY remains, not 5 s from now: the credits start well
  // before the end in some series, and a fixed clock would fire in the middle
  // of them.
  // Autoplay off (Settings > Playback): no countdown; the player leaves at the end.
  if (visivel && serie && !fecharEm && !pergunta && ajustes_proximo_auto()) {
    double resta = durSeg - posSeg;
    // THE STREAM ENDED (Roro, 1.5.35: "when an episode ended nothing happened,
    // it was stuck on the player"). The duration the pipeline reports can be a
    // few seconds longer than the stream, so the position stops short of the
    // last 5 s and the countdown never armed. End of stream is the end.
    if (video_terminou()) resta = 0.0;
    if (resta <= (double)PP_CONTAGEM_S) {
      if (resta < 0.0) resta = 0.0;
      fecharEm = agora + (Uint32)(resta * 1000.0);
      if (!fecharEm) fecharEm = 1;   // 0 quer dizer "sem contagem"
    }
  }

  // The countdown only applies to the next episode.
  //
  // Two things can stop it (sono.c): the sleep timer set to "End of episode",
  // which ends the night here, and SONO_AUTO_MAX episodes in a row with no key
  // pressed, which turns the panel into "Still watching?" and waits for OK.
  if (visivel && fecharEm && agora >= fecharEm) {
    if (sono_fim_episodio()) {
      sono_desligar();
      esconder();
      player_toast(i18n("Timer de sono: o próximo episódio não vai começar"), 8000);
    } else if (sono_perguntar()) {
      fecharEm = 0;
      pergunta = 1;
    } else {
      pedT = proxT; pedE = proxE;
      sono_auto_avancou();
      esconder();
    }
  }
}

int posplay_evento(const SDL_Event *e) {
  int k;
  if (!visivel || e->type != SDL_KEYDOWN) return 0;
  k = e->key.keysym.sym;
  if (k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE ||
      e->key.keysym.scancode == NV_SCANCODE_BACK) {
    // Dismissing CANCELS the countdown and lets the video finish in peace. And it
    // STICKS: closing without marking made the panel come back on the next
    // frame. And it is hiding, not posplay_fechar, precisely because the mark
    // has to survive — the "close; mark again" pair that was here was the same
    // trip-up that erased the OK's request right below.
    esconder();
    return 1;
  }
  // DOWN takes the panel out of the way AND gives the controls back. The owner's
  // request: with the panel on air he wants to be able to go down to the time
  // bar without losing playback. Back only dismisses; DOWN dismisses and shows
  // the player.
  if (k == SDLK_DOWN) {
    esconder();
    return 2;
  }
  if (serie) {
    if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
      pedT = proxT; pedE = proxE; esconder(); return 1;
    }
    return 0;
  }
  { int n = extras_n_relacionados();
    if (n > PP_MAX) n = PP_MAX;
    if (k == SDLK_RIGHT && foco + 1 < n) { foco++; return 1; }
    if (k == SDLK_LEFT  && foco > 0)     { foco--; return 1; }
    if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
      const char *id = extras_relacionado_imdb(foco);
      int alvo = id[0] ? cat_indice_por_imdb(id) : -1;
      if (alvo >= 0) { pedTitulo = alvo; esconder(); }
      // NOT IN THE LOCAL CATALOG, which is the NORMAL case: the related title comes
      // from Trakt and the catalog has the titles of the home rows. Before, OK
      // simply did nothing — the report's "can't click". desc_pedir_titulo is
      // the same path the title page already uses (detail.c:938) to open a
      // related title that we don't have yet.
      else if (id[0]) { desc_pedir_titulo(id); esconder(); }
      return 1;
    } }
  return 0;
}

void posplay_desenhar(Uint32 agora, float baseY) {
  float a = anim, x = NV_DETP_X;
  if (a < 0.01f) return;

  if (serie) {
    // EPISODE CARD, and not the loose-text box of the first version. The owner
    // asked for "igual o card de episodios" (like the episodes card): still on
    // the left, T#E# badge over it, name and state on the right. The measures
    // are those of episodios.c (thumb 184x130) multiplied for the distance of an
    // end-of-episode panel.
    const CatItem *ci = cat_item(idx);
    const CatEp *px = NULL;
    int i, n = cat_n_episodios(idx);
    float cardW = PP_EP_W, cardH = PP_EP_H;
    float cy = baseY - cardH;
    float sobe = (1.0f - a) * 20.0f;
    int resta = fecharEm > agora ? (int)((fecharEm - agora + 999) / 1000) : 0;
    char cab[64], num[40];
    GfxRect card, tr;

    for (i = 0; i < n; i++) {
      const CatEp *e = cat_episodio(idx, i);
      if (e && e->temporada == proxT && e->episodio == proxE) { px = e; break; }
    }
    cy += sobe;

    { TxtLinha t;
      if (pergunta)  snprintf(cab, sizeof cab, "%s", i18n("Ainda está assistindo?"));
      else if (resta > 0) snprintf(cab, sizeof cab, i18n("A seguir em %d s"), resta);
      else           snprintf(cab, sizeof cab, "A seguir");
      t = txt_linha(TXT_DET_META2, cab, 214, 216, 222, 255);
      txt_desenhar_alpha(t, x, cy - t.h - 12.0f, a * 0.92f); }

    // The card ALWAYS has focus: it is the only target on this screen. Without
    // the ring it doesn't read as something that answers to OK — the report's
    // "nao ta pra clicar" (it's not clickable) was half data (OK already worked)
    // and half appearance.
    card.x = x; card.y = cy; card.w = cardW; card.h = cardH;
    { float fr, fg, fb;
      GfxRect anel = { card.x - 3, card.y - 3, card.w + 6, card.h + 6 };
      corFocoPosplay(&fr, &fg, &fb);
      gfx_cor(anel, PP_EP_RAIO / anel.h, fr, fg, fb, a); }
    gfx_cor(card, PP_EP_RAIO / cardH, .085f, .085f, .095f, a);

    tr.x = card.x + PP_EP_PAD; tr.y = card.y + PP_EP_PAD;
    tr.w = PP_EP_THUMB_W; tr.h = cardH - PP_EP_PAD * 2.0f;
    { const char *arte = (px && px->thumb[0]) ? px->thumb
                       : (ci ? ci->backdrop : "");
      GLuint t = arte[0] ? tex_obter_larg(arte, tr.w) : 0;
      gfx_cor(tr, PP_EP_RAIO / tr.h, .19f, .19f, .20f, a);
      if (t) {
        gfx_tex_aspect_atual = tex_aspecto(arte);
        gfx_rect(tr, t, GFX_CARD, 0, 0, 0, PP_EP_RAIO / tr.h, 0, 0, 0, a);
        gfx_tex_aspect_atual = 0.0f;
      } }
    snprintf(num, sizeof num, i18n("T%dE%d"), proxT, proxE);
    { GfxRect selo = { tr.x + 10.0f, tr.y + tr.h - 44.0f, 96.0f, 34.0f };
      gfx_cor(selo, 0.2f, .025f, .025f, .03f, 0.92f * a);
      txt_desenhar_alpha(txt_linha(TXT_MINI, num, 240, 240, 242, 255),
                         selo.x + 14.0f, selo.y + 6.0f, a); }

    { float tx = tr.x + tr.w + 28.0f;
      float tw = card.w - (tx - card.x) - PP_EP_PAD;
      float ty = card.y + PP_EP_PAD + 4.0f;
      TxtLinha t = txt_linha_corta(TXT_TITULO3,
                                   (px && px->nome[0]) ? px->nome : num,
                                   255, 255, 255, 255, tw);
      txt_desenhar_alpha(t, tx, ty, a);
      ty += t.h + 8.0f;
      if (px && (px->data[0] || px->duracao[0])) {
        char est[96];
        snprintf(est, sizeof est, "%s%s%s", px->data,
                 px->data[0] && px->duracao[0] ? " · " : "", px->duracao);
        { TxtLinha l = txt_linha_corta(TXT_PG_FIM, est, 186, 188, 194, 255, tw);
          txt_desenhar_alpha(l, tx, ty, a * 0.92f);
          ty += l.h + 8.0f; } }
      if (px && px->sinopse[0])
        txt_bloco(TXT_PG_FIM, px->sinopse, 186, 188, 194, tx, ty, tw,
                  PP_LD_SIN, a * 0.88f, 2); }

    { TxtLinha t = txt_linha(TXT_DET_META2, pergunta
                             ? "OK para continuar assistindo  ·  Voltar para parar"
                             : "OK para começar agora  ·  Baixo para o player  ·  Voltar para ficar",
                             150, 154, 163, 255);
      txt_desenhar_alpha(t, x, card.y + cardH + 14.0f, a * 0.85f); }
    return;
  }

  // MOVIE: the related titles that Trakt already gave when the title opened.
  { int n = extras_n_relacionados(), i;
    float y, sobe = (1.0f - a) * 20.0f;
    TxtLinha cab;
    if (n > PP_MAX) n = PP_MAX;
    cab = txt_linha(TXT_ROW_TITULO, "Mais como este", 255, 255, 255, 255);
    y = baseY - PP_CARD_H - PP_ROTULO_H - (float)cab.h - 18.0f + sobe;

    // OWN BACKGROUND. The footer gradient is strong only at the base, and this row
    // lives above it: over a bright scene the posters and names vanished. A
    // panel with its own fill doesn't depend on what is behind it — same
    // decision as the pause panel.
    { GfxRect fundo = { x - PP_PAD, y - PP_PAD,
                        NV_TELA_W - (x - PP_PAD) * 2.0f,
                        (float)cab.h + 18.0f + PP_CARD_H + PP_ROTULO_H + PP_PAD * 2.0f };
      gfx_cor(fundo, PP_EP_RAIO / fundo.h, .04f, .04f, .05f, 0.86f * a); }

    txt_desenhar_alpha(cab, x, y, a);
    y += (float)cab.h + 18.0f;
    for (i = 0; i < n; i++) {
      float cx = x + (float)i * (PP_CARD_W + PP_GAP);
      const char *po = extras_relacionado_poster(i);
      GLuint t = po[0] ? tex_obter_larg(po, PP_CARD_W) : 0;
      float raio = ajustes_raio_poster_px() / PP_CARD_W;
      int sel = (i == foco);
      GfxRect r = { cx, y, PP_CARD_W, PP_CARD_H };
      if (sel) {
        float fr, fg, fb;
        GfxRect anel = { cx - 4, y - 4, PP_CARD_W + 8, PP_CARD_H + 8 };
        corFocoPosplay(&fr, &fg, &fb);
        gfx_cor(anel, ajustes_raio_poster_px() / (PP_CARD_W + 8.0f), fr, fg, fb, a);
      }
      if (t) {
        gfx_tex_aspect_atual = tex_aspecto(po);
        gfx_rect(r, t, GFX_CARD, sel ? 1.0f : 0.0f, 0, 0, raio, 0, 0, 0, a);
        gfx_tex_aspect_atual = 0.0f;
      } else {
        // DARK, and the same 0.133 that the title page uses for the poster that
        // hasn't arrived yet. The light skeleton that was here became a WHITE
        // block in the middle of the scene — the owner photographed five of them.
        gfx_cor(r, raio, .133f, .133f, .133f, a);
      }
      { int c = sel ? 255 : 214;
        TxtLinha l = txt_linha_corta(TXT_DET_META2, extras_relacionado_titulo(i),
                                     c, c, c, 255, PP_CARD_W);
        txt_desenhar_alpha(l, cx, y + PP_CARD_H + 10.0f, a * (sel ? 1.0f : 0.86f)); }
    }
    { TxtLinha t = txt_linha(TXT_DET_META2,
                             "OK para abrir  ·  Baixo para o player  ·  Voltar para dispensar",
                             150, 154, 163, 255);
      txt_desenhar_alpha(t, x, y + PP_CARD_H + PP_ROTULO_H - 4.0f, a * 0.85f); } }
}
