#include "esqueleto.h"
#include "episodios.h"
#include "ajustes.h"   /* ajustes_acento: the color of the confirmation check */
#include "idioma.h"
#include "catalogo.h"
#include "descoberta.h"
#include "extras.h"
#include "gfx.h"
#include "tex_cache.h"
#include "text.h"
#include "layout.h"
#include "anim.h"
#include "vistoep.h"
#include "visto.h"
#include "botoes.h"
#include <stdio.h>
#include <string.h>
#include "ponteiro.h"

#define EP_W 720.0f
#define EP_ROW 172.0f
#define EP_TOP 216.0f
static int aberto, titulo, atualT, atualE, temporada, foco, grupo;
static int pedidoT, pedidoE;
static float anim, scroll;
// Speed of the 2nd-order scroll (anim_mola2): soft start, as on the home.
static float velScroll;
static int localizarAtual;
// WHERE THE FOCUS HAS TO BE, BY EPISODE NUMBER — issue #102.
//
// `foco` is a ROW, and a row depends on the list existing. When the catalog
// remounts with the sheet open (cat_definir_tudo zeroes nEps on purpose, and
// the discovery republishes by itself from time to time), the list is empty for
// a few frames: the clamp below pulled `foco` to 0 and, when the episodes came
// back, the sheet was on the first one of the season. That is exactly the
// "goes back to E1 by itself if the person takes long" of the report — what
// holds the person still is the watched menu on top, not it that causes the
// jump.
//
// By keeping the episode NUMBER the focus survives the list disappearing: when
// it comes back, the row is found again.
static int alvoE;
// THE FIRST FRAME'S SCROLL IS THE FINAL ONE, with no spring — the other half of
// #102. The sheet was born with scroll=0 and the spring took it to the current
// episode: to whoever looks, it "loads on E1 and then jumps". Opening already
// in place is not a faster animation, it is no animation.
static int semMolaScroll;

// --- WATCHED MENU ------------------------------------------------------------
//
// Holding OK on a row opens it. The three gestures the owner asked for — this
// episode, up to here, the whole season — are THE SAME BATCH at different sizes
// (vistoep.h), and the direction (mark or unmark) comes from the state of the
// episode in focus: whoever is looking at a watched episode wants to unmark.
// VM_FONTES only appears when the menu is opened FROM OUTSIDE (from the detail
// page): there the short tap on the card already opens the sources and the long
// press now opens this menu, so it has to carry the door it took over. Inside
// the episodes sheet the option does not exist — whoever opened the sheet came
// from the player and already has a source playing; offering it there would be
// a row that leads nowhere.
enum { VM_ESTE = 0, VM_ATE, VM_TEMP, VM_FONTES, VM_N };
// THE SEASON MENU (issue #108, "Pressing 'Season' brings up option to mark
// all as watched"): the same card, opened by the TAB and not by an episode, with
// only the two rows the owner asked for. vmModoTemp chooses which of the two;
// the options are their own indexes because there is no "this" nor "up to
// here" on a tab.
enum { VT_MARCAR = 0, VT_DESMARCAR, VT_N };
static int vmModoTemp;
static int vmQuantos[VM_N];   // size of each option's batch, from the opening
static int montarLote(int idx, int modo, int t, int e, VistoPar *saida, int max);
// Cap of one gesture's batch. 64 was the old one and cut off an anime season.
#define VM_LOTE 256
static int vmAberto, vmFoco, vmVisto;      // vmVisto: the gesture's direction
static Uint32 vmDesde;                     // relogio da pressao longa
static int vmSegurando, vmConsumir;
// CONFIRMATION ON SCREEN AFTER APPLYING: the menu doesn't vanish on the same
// frame; for FEITO_MS it shows a check and "N episodios marcados" (N episodes
// marked) and only then closes. Without this, the only proof that the OK went
// in was looking for the "Visto" in the list, and #70 showed that the person
// pressed again.
#define FEITO_MS 900
static int vmFeito, vmFeitoN, vmFeitoVisto; static Uint32 vmFeitoAte;
static float vmFocoAnim[VM_N];   // eased focus per option (menuDesenhar)

// THE MENU'S TARGET IS EXPLICIT, and not read from the sheet's state.
//
// It depended on `titulo`, `foco`, `temporada` and epLinha(foco) — all internal
// to this screen —, and so could only exist inside it. By storing the target
// the menu now also serves the detail page, where the sheet isn't even open.
static int  vmIdx = -1, vmT, vmE;
static char vmNome[96];
// THE EPISODE'S THUMBNAIL, resolved ONCE at opening. The card shows the art of
// the episode it talks about — without it the menu is four lines of text that
// could be from any title. Searching the catalog every frame would cost a scan
// per episode 60 times a second to draw an image that doesn't change while the
// menu is open.
static char vmThumb[512];   // = CatEp.thumb e CatItem.backdrop; 400 cortava URL longa
static int  vmSo;        // 1 = aberto sozinho, sobre outra tela
static int  vmFontesPed; // consumido por episodios_menu_pediu_fontes()

static int vmOpcoes(void) { return vmModoTemp ? VT_N : vmSo ? VM_N : VM_N - 1; }

// Opens the menu for any episode. `t` is the season NUMBER, not the tab's
// index: the caller from outside has no tabs.
static void menuAbrir(int idx, int t, int e, const char *nome, int so) {
  const CatItem *ci = cat_item(idx);
  if (!ci || !ci->imdb[0]) return;
  vmIdx = idx; vmT = t; vmE = e; vmSo = so; vmModoTemp = 0;
  snprintf(vmNome, sizeof vmNome, "%s", nome ? nome : "");
  vmThumb[0] = 0;
  { int i;
    for (i = 0; i < cat_n_episodios(idx); i++) {
      const CatEp *ce = cat_episodio(idx, i);
      if (ce && ce->temporada == t && ce->episodio == e) {
        snprintf(vmThumb, sizeof vmThumb, "%s", ce->thumb);
        break;
      }
    } }
  // THE DIRECTION COMES FROM THE STATE: whoever is looking at a watched episode
  // wants to unmark. Unknown (-1) counts as not watched.
  vmVisto = vistoep_estado(cat_id_fonte(ci), t, e) == 1 ? 0 : 1;
  // vmConsumir STAYS AT ZERO. The menu opens on the KEYUP of the long press — the
  // OK that opened it has already been RELEASED when we get here — and with 1
  // the next KEYDOWN, which is the real choice, was swallowed as if it were that
  // release. It was the "need to press twice on every option" of #70, since the
  // day the menu was born; the ctxmenu.c rule that this copied opens on KEYDOWN,
  // and there consuming the release makes sense.
  vmAberto = 1; vmFoco = 0; vmConsumir = 0; vmFontesPed = 0;
  vmFeito = 0;
  memset(vmFocoAnim, 0, sizeof vmFocoAnim);
  vmQuantos[VM_ESTE] = 1;
  vmQuantos[VM_ATE]  = montarLote(idx, VM_ATE, t, e, NULL, 0);
  vmQuantos[VM_TEMP] = montarLote(idx, VM_TEMP, t, e, NULL, 0);
  vmQuantos[VM_FONTES] = 0;
}

static int nTemporadas(void) {
  const CatItem *c = cat_item(titulo);
  return c && c->nTemporadas > 0 ? c->nTemporadas : 1;
}
static int numTemporada(int i) {
  const CatItem *c = cat_item(titulo);
  return c && c->nTemporadas > 0 ? c->temporadas[i] : atualT;
}
static const CatEp *epLinha(int linha) {
  int n = cat_n_episodios(titulo);
  for (int i = 0, j = 0; i < n; i++) {
    const CatEp *ep = cat_episodio(titulo, i);
    if (ep && ep->temporada == numTemporada(temporada) && j++ == linha) return ep;
  }
  return NULL;
}
static int nLinhas(void) {
  int n = 0;
  for (int i=0;i<cat_n_episodios(titulo);i++) {
    const CatEp *e=cat_episodio(titulo,i);
    if(e && e->temporada==numTemporada(temporada)) n++;
  }
  return n;
}
// THE BATCH COMES FROM THE CATALOG AND THE MAP, TOGETHER.
//
// Before it came only from the map (vistoep_temporada / vistoep_ate_aqui), and
// the map only ENUMERATES the series when Trakt answered
// /shows/<id>/progress/watched. Without Trakt it only knows what the account
// said was watched — so "Temporada inteira" showed "(0 episodios)" and the OK
// did nothing. It was the episodic half of "without traktv it's not giving me
// the watched".
//
// The catalog (Cinemeta `videos`) lists the episodes that exist; the map adds
// what Trakt knows and the catalog doesn't (specials). An episode that HAS NOT
// AIRED YET stays out (the TMDB schedule gives the visit, the same rule as
// epNaoExibido in detail.c): marking as watched what hasn't come out is the
// error Trakt accepts silently. Catalog season 0 stays out of "up to here" —
// the special only enters if the map brings it, as it already was.
//
// NULL `saida` = only count, as in vistoep.h; the label needs the number.
// The rule lives in vistoep_lote (pure, with a test); here only the catalog is
// joined.
static int montarLote(int idx, int modo, int t, int e, VistoPar *saida, int max) {
  static VistoPar cat[VM_LOTE * 4];
  const CatItem *ci = cat_item(idx);
  int i, nc = 0;
  if (!ci || !ci->imdb[0]) return 0;
  if (modo == VM_ESTE) {
    if (saida && max > 0) { saida[0].temporada = (short)t; saida[0].episodio = (short)e; }
    return 1;
  }
  for (i = 0; i < cat_n_episodios(idx) && nc < VM_LOTE * 4; i++) {
    const CatEp *ce = cat_episodio(idx, i);
    if (!ce) continue;
    cat[nc].temporada = (short)ce->temporada;
    cat[nc].episodio = (short)ce->episodio;
    nc++;
  }
  return vistoep_lote(cat_id_fonte(ci), modo == VM_ATE, t, e, cat, nc,
                      extras_agenda_temporada(), extras_agenda_episodio(),
                      saida, max);
}

// Applies the gesture: builds the batch, changes the local state at once, and
// sends the rest to a thread (visto.c — Trakt, Simkl and account, whichever is
// linked). Returns 0 when there is nothing to do — the case of marking what is
// already marked, which must not spend a request.
//
// WHEN SOMETHING CHANGED, THE WHOLE BATCH GOES, and not only what changed
// locally: the map may say "watched" for one destination (Trakt) and the other
// (Simkl) not know. One request per destination, with all the episodes — never
// one per episode. If nothing changed locally, nothing goes out (the earlier
// rule; the menu says "ja estava", already was).
static int aplicarVisto(int modo, int visto) {
  const CatItem *ci = cat_item(vmIdx);
  VistoPar lote[VM_LOTE];
  int n, mudou;
  if (!ci || !ci->imdb[0]) return 0;
  // THE EPISODE'S SEASON (vmT), and not the selected tab's. They are the same
  // thing inside the sheet, and outside it there is no tab at all.
  n = montarLote(vmIdx, modo, vmT, vmE, lote, VM_LOTE);
  if (n < 1) return 0;
  mudou = vistoep_marcar_lote(cat_id_fonte(ci), lote, n, visto);
  if (!mudou) return 0;
  visto_episodios(cat_id_fonte(ci), ci->tipo[0] ? ci->tipo : "series", lote, n, visto,
                  visto_destinos());
  return mudou;
}

// Opens the menu of SEASON `t` (number, not tab index). The focus is born on
// "Desmarcar" (Unmark) only when the whole season is already watched: it is the
// only case where marking would change nothing.
static void menuAbrirTemporada(int idx, int t, int so) {
  const CatItem *ci = cat_item(idx);
  VistoPar lote[VM_LOTE];
  int n, i, vistos = 0;
  if (!ci || !ci->imdb[0] || t < 0) return;
  menuAbrir(idx, t, 0, ci->titulo, so);
  if (!vmAberto) return;
  vmModoTemp = 1;
  snprintf(vmThumb, sizeof vmThumb, "%s", ci->backdrop);
  n = montarLote(idx, VM_TEMP, t, 0, lote, VM_LOTE);
  for (i = 0; i < n; i++)
    if (vistoep_estado(cat_id_fonte(ci), lote[i].temporada, lote[i].episodio) == 1) vistos++;
  vmFoco = (n > 0 && vistos == n) ? VT_DESMARCAR : VT_MARCAR;
}

void episodios_abrir(int idx, int t, int e) {
  titulo = idx; atualT = t; atualE = e; aberto = 1;
  temporada = foco = 0; grupo = 1; pedidoE = 0; scroll = 0;
  vmAberto = 0; vmSegurando = 0; vmConsumir = 0;
  localizarAtual = 1; alvoE = e; semMolaScroll = 1;
  for (int i = 0; i < nTemporadas(); i++) if (numTemporada(i) == t) temporada = i;
  for (int i = 0; i < nLinhas(); i++) if (epLinha(i)->episodio == e) foco = i;
  desc_episodios(titulo, t);
}
int episodios_aberto(void) { return aberto; }
int   episodios_foco_linha(void) { return foco; }
float episodios_rolagem(void) { return scroll; }
void episodios_fechar(void) { aberto = 0; }
int episodios_escolheu(int *t, int *e) {
  if (!pedidoE) return 0;
  *t = pedidoT; *e = pedidoE; pedidoE = 0; return 1;
}
// The menu itself, separate from who hosts it: the sheet calls from here, and
// the detail page calls through episodios_menu_evento(). The two rules below
// the poster menu learned the hard way (see ctxmenu.c): auto-repeat is never a
// second choice, and the OK that OPENED the menu chooses nothing.
// THE MENU, DRAWN WHEREVER IT IS TOLD. Inside the sheet it is centered over its
// COLUMN (centering on NV_TELA_W would put the menu over the empty space on the
// left, far from the episode it refers to); opened over the detail page, the
// box is the whole screen. The height comes from the number of options, which
// changes with that.
// POINTER (#99) on the watched menu: the option under the cursor gets focus
// (vmFoco, the same as up/down), click is the OK, a click outside closes the
// menu.
static void ponteiroVmOpcao(int i, int b) { (void)b; if (i >= 0 && i < vmOpcoes()) vmFoco = i; }
static void ponteiroVmFora(int a, int b) { (void)a; (void)b; vmAberto = 0; }

// OPEN/CLOSE AND FOCUS ARE SPRINGS (Roro, 2026-12-07: the menu "feels buggy",
// make it nicer with animations). The card rises and fades in, the options
// follow in a short stagger, and the focused pill eases instead of flipping.
// The springs live here so both hosts (sheet and detail page) get them.
static float vmEntrada;
static Uint32 vmTick;

static void menuDesenhar(float x, float larg, float anim) {
  { Uint32 now = SDL_GetTicks();
    float dt = vmTick ? (float)(now - vmTick) / 1000.0f : 0.0f;
    int red = ajustes_animacoes_reduzidas();
    if (dt > 0.1f) dt = 0.1f;
    vmTick = now;
    vmEntrada = red ? (vmAberto ? 1.0f : 0.0f)
                    : anim_mola(vmEntrada, vmAberto ? 1.0f : 0.0f, dt, NV_MOLA_TELA);
    for (int i = 0; i < VM_N; i++)
      vmFocoAnim[i] = red ? (i == vmFoco ? 1.0f : 0.0f)
                          : anim_mola(vmFocoAnim[i], i == vmFoco ? 1.0f : 0.0f, dt, NV_MOLA_FOCO);
  }
  if (!vmAberto && vmEntrada < 0.01f) return;
  anim *= vmEntrada;
  {
    const CatItem *ci=cat_item(vmIdx);
    // CENTERED OVER THE SHEET, and not over the screen. The sheet takes only the
    // EP_W on the right; centering on NV_TELA_W put the menu over the empty space
    // on the left, far from the episode it refers to — visible in the review
    // capture.
    //
    // CAP ON THE WIDTH. Inside the sheet `larg` is its column and the menu fits
    // snug; over the detail page `larg` is the whole screen, and without a cap
    // the menu became a 1848 px strip crossing everything — seen in the review
    // capture. The cap is the width it already had in the sheet, so both places
    // show the SAME menu.
    //
    // THE HEIGHT IS ADDED UP, and not hardcoded. Before it was `120+n*62+62`, a
    // number that didn't say where it came from, and the key hint touched the
    // last pill — 8 px of slack in the TV capture, which on screen reads as text
    // stuck to the button. Now each piece enters the calculation with a name.
    const float PAD=32.0f, TH_W=176.0f, TH_H=99.0f, OPT_H=54.0f, OPT_PASSO=62.0f;
    float ar, ag, ab;
    float tinta = ajustes_acento_tinta(&ar, &ag, &ab);
    int focoTxt = (int)(tinta * 255.0f + 0.5f);
    const float CAB_H=TH_H+22.0f;              // cabecalho: a miniatura manda
    float mw=larg-72.0f;
    float optTop, mh;
    char cab[140];
    int i;
    if (mw > EP_W-72.0f) mw = EP_W-72.0f;
    optTop = PAD + CAB_H;
    mh = optTop + (float)(vmOpcoes()-1)*OPT_PASSO + OPT_H
         + 22.0f    // breathing room before the hint
         + 26.0f    // a dica
         + PAD;     // rodape
    if (vmFeito) mh = optTop + 60.0f + PAD;   // only the check and the phrase
    { GfxRect m={x+(larg-mw)*.5f,(NV_TELA_H-mh)*.5f+(1.0f-vmEntrada)*36.0f,mw,mh};
    if (ponteiro_ativo() && anim > .5f) {
      ponteiro_camada();
      if (!vmFeito) ponteiro_alvo(0, 0, NV_TELA_W, NV_TELA_H, NULL, ponteiroVmFora, 0, 0);
      ponteiro_alvo(m.x, m.y, m.w, m.h, NULL, NULL, 0, 0);
    }
    // Veu proprio: a lista atras tem texto pequeno em tres colunas.
    gfx_cor((GfxRect){0,0,NV_TELA_W,NV_TELA_H},0,0,0,0,.72f*anim);
    // Opaque, neutral card; the accent stays reserved for the focused option, with
    // no light going through the panel and tinting the art behind.
    gfx_cor(m,.05f,.052f,.055f,.068f,.99f*anim);

    // HEADER WITH THE EPISODE'S ART. Without a thumbnail the text takes the whole
    // line, instead of leaving a hole the size of the image that didn't come.
    { float tx=m.x+PAD, tw=mw-PAD*2.0f;
      GLuint th=vmThumb[0]?tex_obter_larg(vmThumb,TH_W):0;
      // The menu header shows the still of the SAME episode: blurred by the same
      // rule as the list (#133), otherwise the menu gave away what it hides.
      // Without a ready copy yet, the text takes the line for one frame.
      if (th && !vmModoTemp && ajustes_desfocar_nao_assistidos()) {
        const CatItem *cv = cat_item(vmIdx);
        if (!(cv && vistoep_estado(cv->imdb, vmT, vmE) == 1))
          th = gfx_desfocado(th, vmThumb);
      }
      if (th) {
        GfxRect r={m.x+PAD,m.y+PAD,TH_W,TH_H};
        gfx_tex_aspect_atual=tex_aspecto(vmThumb);
        gfx_rect(r,th,GFX_CARD,0,0,0,10.0f/TH_H,0,0,0,anim);
        gfx_tex_aspect_atual=0.0f;
        tx=m.x+PAD+TH_W+22.0f; tw=mw-(TH_W+22.0f)-PAD*2.0f;
      }
      // IN THE SEASON MENU the superscript is the season and the big line is the
      // series: there is no episode to talk about, and the direction is in the
      // options.
      if (vmModoTemp) {
        char sob[48];
        snprintf(sob,sizeof sob,i18n("Temporada %d"),vmT);
        txt_desenhar_alpha(txt_linha(TXT_CAPTION2,sob,174,178,188,255),
                           tx,m.y+PAD+6.0f,anim);
        snprintf(cab,sizeof cab,"%s",vmNome);
      } else {
      txt_desenhar_alpha(txt_linha(TXT_CAPTION2,
          vmVisto?i18n("MARCAR COMO ASSISTIDO"):i18n("DESMARCAR COMO ASSISTIDO"),
          174,178,188,255),tx,m.y+PAD+6.0f,anim);
      snprintf(cab,sizeof cab,i18n("T%dE%d · %s"),vmT,vmE,vmNome);
      }
      txt_desenhar_alpha(txt_linha_corta(TXT_HEADLINE,cab,245,248,255,255,tw),
                         tx,m.y+PAD+36.0f,anim);
      (void)tw; }

    if (vmFeito) {
      // The confirmation takes the options' area: a big check in the accent color
      // and the phrase with the NUMBER that the action changed.
      float ar, ag, ab;
      char fr[120];
      GfxRect ck={m.x+PAD,m.y+optTop+8.0f,44.0f,44.0f};
      ajustes_acento(&ar,&ag,&ab);
      gfx_cor((GfxRect){ck.x-8.0f,ck.y-8.0f,60.0f,60.0f},0.5f,ar,ag,ab,anim);
      gfx_icone(ck,"check",focoTxt/255.0f,focoTxt/255.0f,focoTxt/255.0f,anim);
      if (vmFeitoN < 1) snprintf(fr,sizeof fr,"%s",i18n("Nada a mudar: já estava assim"));
      else if (vmFeitoVisto) snprintf(fr,sizeof fr,vmFeitoN==1?i18n("%d episódio marcado como assistido"):i18n("%d episódios marcados como assistidos"),vmFeitoN);
      else snprintf(fr,sizeof fr,vmFeitoN==1?i18n("%d episódio desmarcado"):i18n("%d episódios desmarcados"),vmFeitoN);
      txt_desenhar_alpha(txt_linha_corta(TXT_PLR_CORPO,fr,240,242,247,255,mw-PAD*2.0f-72.0f),
                         m.x+PAD+72.0f,m.y+optTop+8.0f+(44.0f-28.0f)*.5f,anim);
      if (SDL_GetTicks() >= vmFeitoAte) { vmAberto = 0; vmFeito = 0; }
    } else
    for(i=0;i<vmOpcoes();i++) {
      // Stagger: each option arrives 6% of the spring later and 14 px lower.
      float ai=(vmEntrada-(float)i*0.06f)/(1.0f-(float)i*0.06f);
      if (ai<0.0f) ai=0.0f;
      if (ai>1.0f) ai=1.0f;
      GfxRect r={m.x+24,m.y+optTop+(float)i*OPT_PASSO+(1.0f-ai)*14.0f,mw-48,OPT_H};
      float f=vmFocoAnim[i];
      if (anim > .5f) ponteiro_alvo(r.x, r.y, r.w, r.h, ponteiroVmOpcao, NULL, i, 0);
      const char *nomeIcone;
      char rot[120];
      int quantos;
      // THE NUMBER IN THE LABEL, and not only the verb: "mark 7 episodes" is a
      // different decision from "mark 1", and the person has to see which of the
      // two they are about to take. It comes from the map, which is the same one
      // the action will use. THE SAME montarLote as the action: counting from one
      // source and acting on another would make the label promise one number and
      // the OK change another. COUNTED ONCE, at opening (vmQuantos): the
      // calculation scans the whole map and catalog and deduplicates, and doing
      // that per option at 60 frames per second was wasted work — the batch
      // doesn't change while the menu is open.
      quantos=vmModoTemp?vmQuantos[VM_TEMP]:(i<VM_FONTES?vmQuantos[i]:0);
      (void)ci;
      if(vmModoTemp) {
        // The two phrases of the owner's request, and the number with them: it is the
        // same rule as "Temporada inteira (N episodios)" — the person sees the
        // size of the gesture before applying it.
        snprintf(rot,sizeof rot,
                 i==VT_MARCAR?i18n("Marcar temporada como assistida (%d)")
                             :i18n("Desmarcar temporada (%d)"),quantos);
        nomeIcone=i==VT_MARCAR?"visto":"naovisto";
      } else if(i==VM_ESTE) {
        // THE LABEL CHANGES WITH THE DIRECTION. The two halves of the ternary were
        // identical ("Este episódio" on both sides) and neither went through
        // i18n — in English the line came out in Portuguese.
        snprintf(rot,sizeof rot,"%s",
                 vmVisto?i18n("Marcar este episódio"):i18n("Desmarcar este episódio"));
        nomeIcone=vmVisto?"visto":"naovisto";
      } else if(i==VM_ATE) {
        snprintf(rot,sizeof rot,
                 quantos==1?i18n("Até aqui (%d episódio)")
                          :i18n("Até aqui (%d episódios)"),quantos);
        nomeIcone="avancar";
      } else if(i==VM_TEMP) {
        snprintf(rot,sizeof rot,
                 quantos==1?i18n("Temporada inteira (%d episódio)")
                          :i18n("Temporada inteira (%d episódios)"),quantos);
        nomeIcone="episodios";
      } else {
        snprintf(rot,sizeof rot,"%s",i18n("Fontes deste episódio"));
        nomeIcone="fontes";
      }
      // The same primary button as the app: solid accent, ink by contrast and
      // a short light behind the target, with no glass, ring or second frame.
      botao_pilula(r,rot,nomeIcone,f,1,1,anim*ai);
    }
    // THE HINT STAYS BELOW THE LAST OPTION, with 22 of slack and not 8. With 8 it
    // touched the "Fontes deste episódio" pill — in the TV capture the two lines
    // read as one thing. The offset comes from the SAME calculation that sized
    // the card, so changing the number of options doesn't misalign it again (that
    // is how the footer once went OVER the third row).
    if (!vmFeito)
    txt_bloco(TXT_CAPTION,"↑ ↓  Escolher   ·   OK  Aplicar   ·   Voltar  Fechar",
              155,159,169,m.x+28,
              m.y+optTop+(float)(vmOpcoes()-1)*OPT_PASSO+OPT_H+22.0f,
              mw-56,26,anim*.86f,1); }
  }
}

static void menuEvento(const SDL_Event *ev) {
  SDL_Keycode ko = ev->key.keysym.sym;
  int ehOk = (ko == SDLK_RETURN || ko == SDLK_KP_ENTER || ko == SDLK_SPACE);
  if (ev->type == SDL_KEYUP && ehOk) { vmConsumir = 0; return; }
  if (ev->type != SDL_KEYDOWN) return;
  if (ehOk && (ev->key.repeat || vmConsumir)) return;
  if (ko == SDLK_UP)   { if (vmFoco > 0) vmFoco--; return; }
  if (ko == SDLK_DOWN) { if (vmFoco < vmOpcoes() - 1) vmFoco++; return; }
  if (vmFeito) { vmAberto = 0; vmFeito = 0; return; }   // qualquer tecla encerra a confirmacao
  if (ehOk) {
    if (vmModoTemp) {
      int v = vmFoco == VT_MARCAR;
      vmFeitoN = aplicarVisto(VM_TEMP, v);
      vmFeitoVisto = v;
      vmFeito = 1; vmFeitoAte = SDL_GetTicks() + FEITO_MS;
      return;
    }
    if (vmFoco == VM_FONTES) { vmFontesPed = 1; vmAberto = 0; return; }
    vmFeitoN = aplicarVisto(vmFoco, vmVisto);
    vmFeitoVisto = vmVisto;
    vmFeito = 1; vmFeitoAte = SDL_GetTicks() + FEITO_MS;
    return;
  }
  vmAberto = 0;   // qualquer outra tecla fecha
}

void episodios_evento(const SDL_Event *ev) {
  if (!aberto) return;
  { SDL_Keycode ko = ev->key.keysym.sym;
    int ehOk = (ko == SDLK_RETURN || ko == SDLK_KP_ENTER || ko == SDLK_SPACE);

    // THE MENU EATS THE KEY WHILE IT IS ON. Same rule as the poster menu: it is
    // the most recent thing on the screen and it is what the person is looking
    // at.
    if (vmAberto) { menuEvento(ev); return; }

    // LONG PRESS ON THE SEASON TAB (issue #108): opens the season menu. The short
    // tap keeps going down to the list, and was moved to KEYUP for the same
    // reason as the episode row below — only the release knows the duration.
    if (ehOk && grupo == 0) {
      if (ev->type == SDL_KEYDOWN && !ev->key.repeat) {
        vmSegurando = 1; vmDesde = SDL_GetTicks(); return;
      }
      if (ev->type == SDL_KEYUP) {
        int foiAqui = vmSegurando;
        Uint32 dur = foiAqui ? SDL_GetTicks() - vmDesde : 0;
        vmSegurando = 0;
        if (!foiAqui) return;
        if (dur >= NV_HOLD_MS) { menuAbrirTemporada(titulo, numTemporada(temporada), 0); return; }
        grupo = 1;
        if (!nLinhas()) desc_episodios(titulo, numTemporada(temporada));
        return;
      }
    }
    // LONG PRESS ON AN EPISODE ROW. Only in the list group: over the header there
    // is no episode to mark.
    if (ehOk && grupo == 1) {
      if (ev->type == SDL_KEYDOWN && !ev->key.repeat) {
        vmSegurando = 1; vmDesde = SDL_GetTicks(); return;
      }
      if (ev->type == SDL_KEYUP) {
        // THE GUARD CHECKS WHETHER IT WAS PRESSED HERE, and not the duration.
        // Releasing without having pressed on this layer is not a click — the
        // one on top may have closed on KEYDOWN and the KEYUP leaked down to here;
        // it is the same guard that home.c, detail.c and ctxmenu.c already have,
        // for the same defect.
        //
        // TESTING `dur != 0` INSTEAD SWALLOWS THE QUICK TAP: press and release in
        // the same millisecond give dur=0, which is legitimate. That is how the
        // first version was, and tests/player.sh caught it on the first round.
        int foiAqui = vmSegurando;
        Uint32 dur = foiAqui ? SDL_GetTicks() - vmDesde : 0;
        vmSegurando = 0;
        if (!foiAqui) return;
        if (dur >= NV_HOLD_MS) {
          const CatEp *e2 = epLinha(foco);
          if (e2) menuAbrir(titulo, e2->temporada, e2->episodio, e2->nome, 0);
          return;
        }
        // SHORT TAP OPENS THE EPISODE, and the action happens HERE and not in the
        // old branch down below: the KEYUP is the only moment that knows the
        // DURATION, and it is what separates opening from holding. Leaving that to
        // the KEYDOWN would make the long press never exist, because the episode
        // would already have opened.
        { const CatEp *e2 = epLinha(foco);
          if (e2) {
            if (e2->temporada != atualT || e2->episodio != atualE) {
              pedidoT = e2->temporada; pedidoE = e2->episodio;
            }
            aberto = 0;
          } }
        return;
      }
    }
    if (ev->type == SDL_KEYUP) { vmSegurando = 0; return; }
  }
  if (ev->type != SDL_KEYDOWN) return;
  SDL_Keycode k = ev->key.keysym.sym;
  // THE OK WAS ALREADY DECIDED ON THE KEYUP above (it is the only way to know
  // the DURATION). Letting the KEYDOWN fall into the old branch would open the
  // episode before the long press could exist.
  if ((k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) && grupo >= 0)
    return;
  if(k==SDLK_r) { desc_episodios(titulo,numTemporada(temporada)); return; }
  if (k == SDLK_ESCAPE || k == SDLK_BACKSPACE || k == SDLK_DELETE || k == SDLK_AC_BACK) {
    aberto = 0; return;
  }
  int nt = nTemporadas(), n = nLinhas();
  if (k == SDLK_UP) { if (grupo == 1 && foco > 0) foco--; else grupo--; }
  if (k == SDLK_DOWN) { if (grupo < 1) grupo++; else if (foco < n - 1) foco++; }
  if (grupo < -1) grupo = -1;
  if (grupo == 0 && (k == SDLK_LEFT || k == SDLK_RIGHT)) {
    int nova = temporada + (k == SDLK_RIGHT ? 1 : -1);
    if (nova >= 0 && nova < nt) {
      temporada = nova; foco = 0; scroll = 0;
      // SWITCHING TABS IS AN EXPLICIT REQUEST to restart the list: here the top
      // is the right place, and the target becomes the first episode of the new
      // season (the synchronizer in episodios_atualizar writes it on the next
      // frame, when the list is already its own).
      localizarAtual = 0; semMolaScroll = 1;
      desc_episodios(titulo, numTemporada(temporada));
    }
  }
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
    if (grupo == -1) aberto = 0;
    else if (grupo == 0) {
      grupo = 1;
      if (!n) desc_episodios(titulo,numTemporada(temporada));
    }
    else {
      const CatEp *ep = epLinha(foco);
      if (ep) {
        if (ep->temporada != atualT || ep->episodio != atualE) {
          pedidoT = ep->temporada; pedidoE = ep->episodio;
        }
        aberto = 0;
      }
    }
  }
}
void episodios_atualizar(float dt) {
  anim = anim_mola(anim, aberto ? 1 : 0, dt, NV_MOLA_TELA);
  if(!aberto && anim<.005f) return;
  desc_episodios_pendente();
  int n = nLinhas();
  // THE LIST VANISHED: IT IS NOT "GO BACK TO THE START", IT IS "WAIT" — issue
  // #102. Rearms the location instead of letting the clamp below zero the focus;
  // whoever knows where the person was is alvoE, and it doesn't depend on the
  // list.
  if (!n) localizarAtual = 1;
  else if (localizarAtual) {
    for (int i = 0; i < n; i++) {
      const CatEp *l = epLinha(i);
      if (l && l->episodio == alvoE) { foco = i; break; }
    }
    // NO SPRING on the frame where the row is found: the list arrived after the
    // sheet opened, and animating from here is the jump the report describes.
    localizarAtual = 0; semMolaScroll = 1;
  }
  if (foco >= n) foco = n > 0 ? n - 1 : 0;
  // THE TARGET FOLLOWS THE FOCUS while the list exists — and as soon as the
  // person moves with the d-pad (or switches tabs) it updates what will be found
  // again later.
  if (n) { const CatEp *l = epLinha(foco); if (l) alvoE = l->episodio; }
  float area = NV_TELA_H - EP_TOP - 36;
  float max = n * EP_ROW - area;
  float alvo = scroll;
  if(foco*EP_ROW<scroll) alvo=foco*EP_ROW;
  if((foco+1)*EP_ROW>scroll+area) alvo=(foco+1)*EP_ROW-area;
  if (alvo > max) alvo = max;
  if (alvo < 0) alvo = 0;
  if (semMolaScroll) { scroll = alvo; velScroll = 0.0f; }
  else scroll = anim_mola2(&velScroll, scroll, alvo, dt, NV_MOLA2_SCROLL);
  semMolaScroll = 0;
}
// POINTER (#99) on the sheet: row and "Fechar" (Close) focus like the arrows;
// the season tab switches only on CLICK (switching on hover would reload the
// list from under the hand). Clicking outside the panel closes it.
static void ponteiroEpLinha(int i, int b) { (void)b; if (i >= 0 && i < nLinhas()) { grupo = 1; foco = i; } }
static void ponteiroEpFechar(int a, int b) { (void)a; (void)b; grupo = -1; }
static void ponteiroEpFora(int a, int b) { (void)a; (void)b; aberto = 0; }
static void ponteiroEpTemporada(int i, int b) {
  (void)b;
  if (i < 0 || i >= nTemporadas()) return;
  grupo = 0;
  if (i == temporada) return;
  temporada = i; foco = 0; scroll = 0;
  localizarAtual = 0; semMolaScroll = 1;
  desc_episodios(titulo, numTemporada(temporada));
}

void episodios_desenhar(void) {
  if (anim < .005f) return;
  float x = NV_TELA_W - EP_W + (1 - anim) * EP_W;
  float ar, ag, ab;
  float tinta = ajustes_acento_tinta(&ar, &ag, &ab);
  int focoTxt = (int)(tinta * 255.0f + 0.5f);
  gfx_cor((GfxRect){0,0,NV_TELA_W,NV_TELA_H},0,.02f,.02f,.025f,.35f*anim);
  gfx_cor((GfxRect){x,0,EP_W,NV_TELA_H},.025f,.038f,.041f,.052f,anim);
  // The hierarchy comes from typography and surfaces, not from a halo at the top:
  // the colored light washed out the background and competed with the focused
  // season and row.
  txt_desenhar_alpha(txt_linha(TXT_PAINEL_TITULO,"Episódios",240,241,243,255),x+40,44,anim);
  int ptr = aberto && anim > .5f && !vmAberto && ponteiro_ativo();
  if (ptr) {
    ponteiro_alvo(0, 0, x, NV_TELA_H, NULL, ponteiroEpFora, 0, 0);
    ponteiro_alvo(x, 0, EP_W, NV_TELA_H, NULL, NULL, 0, 0);
    ponteiro_alvo(x+EP_W-146, 44, 110, 50, ponteiroEpFechar, NULL, 0, 0);
  }
  { int cor=grupo==-1?focoTxt:190;
    // Ghost action: no permanent box, the surface appears only when it gets
    // focus, with the same restrained tone used by the season selection.
    if (grupo==-1)
      gfx_cor((GfxRect){x+EP_W-146,44,110,50},.3f,
              tinta>.5f?.15f+ar*.10f:.78f,
              tinta>.5f?.065f+ag*.03f:.79f,
              tinta>.5f?.09f+ab*.045f:.82f,anim);
    txt_desenhar_alpha(txt_linha(TXT_PG_ROTULO,"Fechar",cor,cor,cor,255),x+EP_W-130,55,anim); }
  gfx_recorte(x+36,120,EP_W-72,64);
  int primeira = temporada > 1 ? temporada - 1 : 0;
  for (int i = primeira; i < nTemporadas() && i < primeira+3; i++) {
    float tx = x+40+(i-primeira)*212;
    int sel = i == temporada;
    if (ptr) ponteiro_alvo(tx, 120, 196, 64, NULL, ponteiroEpTemporada, i, 0);
    int br=sel?focoTxt:210, bg=sel?focoTxt:210, bb=sel?focoTxt:210;
    // The season is a tab, not a filled button: the accent on the text and the
    // short stroke show the selection without competing with the list's
    // thumbnails.
    char s[48]; snprintf(s,sizeof s,i18n("Temporada %d"),numTemporada(i));
    TxtLinha l=txt_linha(TXT_PG_ROTULO,s,br,bg,bb,255);
    txt_desenhar_alpha(l,tx+(196-l.w)*.5f,138,anim);
    if (sel) {
      float trilho = l.w + 16.0f;
      gfx_cor((GfxRect){tx+(196-trilho)*.5f,180,trilho,3},1.5f,ar,ag,ab,
              anim*(grupo==0?1.0f:.62f));
    }
  }
  gfx_sem_recorte();
  gfx_recorte(x+36,EP_TOP,EP_W-72,NV_TELA_H-EP_TOP-32);
  int n=nLinhas();
  for (int i=0;i<n;i++) {
    float y=EP_TOP+i*EP_ROW-scroll;
    if (y+EP_ROW<EP_TOP || y>NV_TELA_H-32) continue;
    const CatEp *ep=epLinha(i);
    int sel=grupo==1 && i==foco;
    GfxRect row={x+40,y,EP_W-80,EP_ROW-14};
    GfxRect r=row;
    if (ptr) {
      float t = y < EP_TOP ? EP_TOP : y;
      float b = y + row.h > NV_TELA_H - 32 ? NV_TELA_H - 32 : y + row.h;
      if (b > t) ponteiro_alvo(row.x, t, row.w, b - t, ponteiroEpLinha, NULL, i, 0);
    }
    // Each episode gets a dark base, almost merged into the panel; the focus
    // rises to plum. The short difference preserves the rhythm of the cards
    // without stacking borders or letting the pink accent dominate the sheet.
    if (sel) {
      if (tinta < .5f) {
        // A white accent asks for a light surface: the dark ink returned by
        // ajustes_acento_tinta now has real contrast, not just theoretical.
        gfx_cor(row,.12f,.78f,.79f,.82f,.98f*anim);
      } else {
        gfx_cor(row,.12f,.088f+ar*.055f,.075f+ag*.035f,
                .09f+ab*.045f,.98f*anim);
      }
    } else {
      gfx_cor(row,.12f,.062f,.066f,.079f,.92f*anim);
    }
    r.x+=3; r.y+=3; r.w-=6; r.h-=6;
    const CatItem *ci=cat_item(titulo);
    const char *arte=ep->thumb[0]?ep->thumb:(ci?ci->backdrop:"");
    GLuint tex=tex_obter_larg(arte,184);
    // A still that doesn't exist (neither metahub nor TMDB): the series' background,
    // with the badge's T%dE%d on top, instead of the empty frame. See detail.c.
    if(!tex&&ep->thumb[0]&&tex_falhou(ep->thumb)&&ci){
      const char *res=ci->backdrop[0]?ci->backdrop:ci->poster;
      GLuint t3=res[0]?tex_obter_larg(res,184):0;
      if(t3){arte=res;tex=t3;}
    }
    GfxRect tr={x+54,y+14,184,130};
    gfx_cor(tr,.10f,sel?.16f:.145f,sel?.17f:.15f,sel?.20f:.17f,anim);
    // BLURRING UNWATCHED (#133), with the same rule as the detail card:
    // only what the map states as watched stays sharp — and what is playing
    // now, which the person is already seeing. Without a ready copy, the
    // background stays.
    if(tex&&ajustes_desfocar_nao_assistidos()&&
       !(ep->temporada==atualT&&ep->episodio==atualE)&&
       !(ci&&vistoep_estado(cat_id_fonte(ci),ep->temporada,ep->episodio)==1))
      tex=gfx_desfocado(tex,arte);
    if(tex){gfx_tex_aspect_atual=tex_aspecto(arte);gfx_rect(tr,tex,GFX_CARD,0,0,0,.10f,0,0,0,anim);gfx_tex_aspect_atual=0;}
    char num[40];snprintf(num,sizeof num,i18n("T%dE%d"),ep->temporada,ep->episodio);
    gfx_cor((GfxRect){tr.x+8,tr.y+92,72,30},.15f,
            sel?.045f:.025f,sel?.048f:.025f,sel?.06f:.03f,.92f*anim);
    { int badgeTxt = sel && tinta < .5f ? 242 : sel ? focoTxt : 240;
      txt_desenhar_alpha(txt_linha(TXT_MINI,num,badgeTxt,badgeTxt,
                                   sel && tinta < .5f ? 245 : badgeTxt,255),
                         tr.x+15,tr.y+97,anim); }
    float tx=x+260, w=EP_W-310;
    txt_desenhar_alpha(txt_linha_corta(TXT_PAINEL_ITEM,ep->nome[0]?ep->nome:num,
                                       sel?focoTxt:242,sel?focoTxt:243,
                                       sel?focoTxt:245,255,w),tx,y+16,anim);
    int atual=ep->temporada==atualT && ep->episodio==atualE;
    // THE STATE COMES FROM THE MAP, and no longer from extras.c's [20][40]
    // matrix. The matrix only stores the "yes": it doesn't distinguish "didn't
    // watch" from "don't know", and silently cut off season 21 and episode 40.
    // The map distinguishes, and it is what the batch-marking actions change —
    // drawing from one source and acting on another would make the row not
    // change after the gesture.
    const CatItem *cim=cat_item(titulo);
    int visto=cim?vistoep_estado(cim->imdb,ep->temporada,ep->episodio):-1;
    char estado[96];
    if(atual) snprintf(estado,sizeof estado,"Reproduzindo agora");
    else if(visto==1) snprintf(estado,sizeof estado,i18n("✓ Assistido%s%s"),ep->duracao[0]?" · ":"",ep->duracao);
    else snprintf(estado,sizeof estado,"%s%s%s",ep->data,ep->data[0]&&ep->duracao[0]?" · ":"",ep->duracao);
    if (atual)
      gfx_cor((GfxRect){tx-18,y+25,8,8},.5f,ar,ag,ab,.95f*anim);
    { int er,eg,eb;
      if (atual) { er=sel?focoTxt:(int)(ar*255.0f+0.5f); eg=sel?focoTxt:(int)(ag*255.0f+0.5f); eb=sel?focoTxt:(int)(ab*255.0f+0.5f); }
      else if (visto==1) er=eg=eb=sel?focoTxt:198;
      else er=eg=eb=sel?focoTxt:180;
      TxtLinha le=txt_linha_corta(TXT_PG_FIM,estado,er,eg,eb,255,w);
      txt_desenhar_alpha(le,tx,y+48,anim);
      // TMDB vote per episode (issue #87), in the same dark badge that the episode
      // card on the detail page uses for Trakt and TMDB.
      if(ep->nota>0){
        char valor[32];
        snprintf(valor,sizeof valor,ajustes_idioma_ingles()?"TMDB %d.%d":"TMDB %d,%d",ep->nota/10,ep->nota%10);
        TxtLinha ln=txt_linha(TXT_PG_FIM,valor,229,231,236,255);
        GfxRect selo={tx+le.w+10,y+45,ln.w+14,26};
        gfx_cor(selo,.18f,sel?.08f:.15f,sel?.085f:.15f,sel?.10f:.17f,.94f*anim);
        txt_desenhar_alpha(ln,selo.x+7,y+48,anim);
      } }
    txt_bloco(TXT_PG_FIM,ep->sinopse,sel?focoTxt*.78f:186,sel?focoTxt*.80f:188,
             sel?focoTxt*.84f:194,tx,y+78,w,25,anim,3);
  }
  if(!n && ajustes_estilo16() && desc_episodios_carregando(titulo)) {
    // 1.6: three episode rows taking shape while the list loads.
    for(int k=0;k<3;k++) {
      float yk=EP_TOP+40+k*150;
      gfx_esqueleto((GfxRect){x+56,yk,240,135},.12f,NV_COR_ESQUELETO_R,NV_COR_ESQUELETO_G,NV_COR_ESQUELETO_B,anim);
      esq_barra(x+320,yk+10,320,26,anim);
      esq_linhas(x+320,yk+56,EP_W-440,2,30,anim*.8f);
    }
  } else
  if(!n) txt_bloco(TXT_PG_FIM,desc_episodios_carregando(titulo)?
    "Carregando episódios…":"Episódios indisponíveis. Selecione a temporada e pressione OK para tentar novamente.",
    196,198,204,x+56,EP_TOP+40,EP_W-112,28,anim,4);
  gfx_sem_recorte();
  if(n) {
    char contador[48];snprintf(contador,sizeof contador,i18n("%d de %d episódios"),foco+1,n);
    txt_desenhar_alpha(txt_linha(TXT_MINI,contador,170,173,181,255),x+40,NV_TELA_H-26,anim);
  }
  // GESTURE HINT, written on the screen. A long press doesn't discover itself on
  // a D-pad — it was the lesson of the poster menu, which got the same line.
  if(n && grupo==1 && !vmAberto) {
    txt_desenhar_alpha(txt_linha(TXT_MINI,"Segure OK para marcar como assistido",
                                 174,177,186,255),x+300,NV_TELA_H-26,anim*.9f);
  }
  // The same hint on the tab: the season gesture doesn't discover itself either.
  if(grupo==0 && !vmAberto) {
    txt_desenhar_alpha(txt_linha(TXT_MINI,i18n("Segure OK para marcar a temporada"),
                                 174,177,186,255),x+300,NV_TELA_H-26,anim*.9f);
  }

  menuDesenhar(x, EP_W, anim);
  
}

// --- THE MENU ALONE, OVER ANOTHER SCREEN -------------------------------------
//
// The detail page uses this. See the comment on VM_FONTES: there the short tap
// on the card opens the sources and the long press now opens this menu, so it
// carries the door it took over.
void episodios_menu_visto(int idxCat, int temporada, int episodio,
                          const char *nome) {
  menuAbrir(idxCat, temporada, episodio, nome, 1);
}
void episodios_menu_temporada(int idxCat, int temporada) {
  menuAbrirTemporada(idxCat, temporada, 1);
}
int  episodios_lote(int idxCat, int temporada, VistoPar *saida, int max) {
  return montarLote(idxCat, VM_TEMP, temporada, 0, saida, max);
}
int  episodios_menu_modo_temporada(void) { return vmAberto && vmModoTemp; }
int  episodios_menu_aberto(void) { return vmAberto && vmSo; }
int  episodios_menu_aberto_qualquer(void) { return vmAberto; }
void episodios_menu_evento(const SDL_Event *e) {
  if (vmAberto && vmSo) menuEvento(e);
}
void episodios_menu_desenhar(void) {
  if (vmSo) menuDesenhar(0.0f, (float)NV_TELA_W, 1.0f);
}
void episodios_menu_consumir_ok(void) { if (vmAberto) vmConsumir = 1; }
int  episodios_menu_pediu_fontes(void) { int v = vmFontesPed; vmFontesPed = 0; return v; }
