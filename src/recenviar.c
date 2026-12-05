// See recenviar.h for why these screens left ctxmenu.c.
//
// THREE SCREENS IN THE SAME FRAME, and not three modules: "Para quem?" (To
// whom?), "O que dizer?" (What to say?) and "Amigos" (Friends) have the same
// box, the same focus, the same Back and the same scrollable list. What changes
// between them is the list of rows and the header.
//
// THE KEYBOARD DOESN'T LIVE HERE. Typing the code opens teclado.c on top of
// this modal, and this modal only reads the result — the same contract the
// rest of the app uses for stacked layers.
#include "recenviar.h"
#include "recomenda.h"
#include "teclado.h"
#include "gfx.h"
#include "text.h"
#include "anim.h"
#include "layout.h"
#include "ajustes.h"
#include "idioma.h"
#include "tex_cache.h"
#include "artehero.h"
#include "botoes.h"
#include <stdio.h>
#include <string.h>

// WIDER THAN THE CONTEXT MENU (720), and the difference has a measurement
// behind it: the six boxes of the pairing code need 646px to fit legibly at
// three meters, and inside 720 with 44 of inset on both sides only 632 were
// left. Shrinking the character box to fit would undo the only reason the
// screen exists.
#define RE_W        860.0f
#define RE_PAD       48.0f
// THE ROW IS THE APP'S PRIMARY BUTTON (botoes.h), the same 72 px pill as the
// poster menu, the watched menu and the sources sheet. Here it was a 86 px
// glass card with radius 14 — the owner (23/09/2026): "o accent nao esta no
// mesmo estilo dos outros menus" (the accent isn't in the same style as the
// other menus).
#define RE_LINHA     BOTAO_H_PRIMARIO
#define RE_GAP       BOTAO_GAP
#define RE_RODAPE    70.0f
#define RE_JANELA     5        // visible rows before the list scrolls
#define RE_INTERNO  (RE_W - RE_PAD * 2.0f)

// Box for one character of the code. See the same decision in teclado.c: split
// per character so it can be DICTATED over the phone without miscounting letters.
#define RE_COD_W     96.0f
#define RE_COD_H    116.0f
#define RE_COD_GAP   14.0f

// TITLE LOGO, never the poster: the horizontal art identifies the work without
// repeating the cover the owner already saw on the previous screen. It enters in
// the typographic place of the work's name; at the message step it sits below
// the recipient's name.
#define RE_LOGO_W   280.0f
#define RE_LOGO_H    64.0f
#define RE_LOGO_CAB 184.0f

enum { RE_PAG_CONTATOS = 0, RE_PAG_MODELOS, RE_PAG_AMIGOS };

static int   aberto, pagina, foco, topo;
static float anim;
static int   temItem;              // 0 when it opened straight on the friends screen
static int   voltaParaContatos;    // "Amigos" (Friends) came from inside the send flow
static CatItem item;               // COPIA; ver recenviar.h
static RecContato ctts[REC_CONTATOS_MAX];
static int   nCtts;
static char  alvoId[96], alvoNome[64];
static char  aviso[192];
static Uint32 fecharEm;
static int   confirmandoRemover = -1;   // index of the contact to remove, or -1
// FOCUS SPRING PER ROW, like focoAnim in ctxmenu.c: the fill enters the
// highlight in ~120 ms instead of jumping. One slot per possible row.
#define RE_MAXL (REC_CONTATOS_MAX + 2)
static float focoAnim[RE_MAXL];

static int teclaOk(SDL_Keycode k) {
  return k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE;
}

static void recarregarContatos(void) {
  nCtts = recomenda_contatos(ctts, REC_CONTATOS_MAX);
}

int recenviar_aberto(void) { return aberto; }

static void abrirComum(void) {
  aberto = 1;
  foco = 0; topo = 0;
  alvoId[0] = 0; alvoNome[0] = 0;
  aviso[0] = 0; fecharEm = 0;
  confirmandoRemover = -1;
  memset(focoAnim, 0, sizeof focoAnim);
  recarregarContatos();
  // The list is already on the device (recomenda.c keeps it from the last
  // cycle); the parallel request is for the case where a friend joined since the
  // last 60 s probe.
  recomenda_pedir_agora();
  recomenda_envio_limpar();
  recomenda_vinculo_limpar();
  recomenda_trakt_limpar();
}

int recenviar_abrir(const CatItem *ci) {
  if (!recomenda_ativo() || !ci || !ci->imdb[0]) return 0;
  item = *ci;
  temItem = 1;
  voltaParaContatos = 0;
  pagina = RE_PAG_CONTATOS;
  abrirComum();
  return 1;
}

int recenviar_abrir_amigos(void) {
  if (!recomenda_ativo()) return 0;
  memset(&item, 0, sizeof item);
  temItem = 0;
  voltaParaContatos = 0;
  pagina = RE_PAG_AMIGOS;
  abrirComum();
  return 1;
}

// --- ROWS OF EACH PAGE -------------------------------------------------------
//
// ONE FUNCTION TO COUNT AND ONE TO LABEL, and both the drawing and the event
// use both. While this was in ctxmenu.c the count lived in one `switch` and the
// label in another, and the extra "Adicionar um amigo" (Add a friend) row would
// have had to be remembered in both.

// On the contacts screen the LAST row is always "Adicionar um amigo" (Add a
// friend) — including (and especially) when the list is empty. A screen that
// only says "there is nobody" is a closed door.
static int nLinhas(void) {
  if (pagina == RE_PAG_CONTATOS) return nCtts + 1;
  if (pagina == RE_PAG_MODELOS)  return REC_MODELOS;
  return 2 + nCtts;   // search on Trakt, type a code, and each contact
}

static const char *rotulo(int i) {
  static char buf[160];
  if (pagina == RE_PAG_CONTATOS)
    return (i >= 0 && i < nCtts) ? ctts[i].nome : "Adicionar um amigo";
  if (pagina == RE_PAG_MODELOS) {
    const char *m = recomenda_modelo(i);
    return m ? m : "";
  }
  if (i == 0) return "Procurar amigos do Trakt agora";
  if (i == 1) return "Digitar o código de um amigo";
  if (i - 2 >= nCtts) return "";
  if (confirmandoRemover == i - 2) {
    // TWO CONFIRMATIONS TO DELETE, and the second is the row itself: a distracted
    // OK on a list of names can't undo a link that cost a code dictated over the
    // phone. The server deletes BOTH sides.
    snprintf(buf, sizeof buf, i18n("Remover %s? OK confirma"), ctts[i - 2].nome);
    return buf;
  }
  return ctts[i - 2].nome;
}

static void ajustarJanela(void) {
  int n = nLinhas();
  if (foco < 0) foco = 0;
  if (foco >= n) foco = n > 0 ? n - 1 : 0;
  if (foco < topo) topo = foco;
  if (foco >= topo + RE_JANELA) topo = foco - RE_JANELA + 1;
  if (topo < 0) topo = 0;
}

static void irPara(int pag) {
  pagina = pag;
  foco = 0; topo = 0;
  confirmandoRemover = -1;
  memset(focoAnim, 0, sizeof focoAnim);
}

// --- EVENTOS -----------------------------------------------------------------

static void aplicar(void) {
  int n = nLinhas();
  if (n < 1) return;
  if (pagina == RE_PAG_CONTATOS) {
    if (foco >= nCtts) {
      voltaParaContatos = 1;
      irPara(RE_PAG_AMIGOS);
      return;
    }
    snprintf(alvoId,   sizeof alvoId,   "%s", ctts[foco].id);
    snprintf(alvoNome, sizeof alvoNome, "%s", ctts[foco].nome);
    irPara(RE_PAG_MODELOS);
    return;
  }
  if (pagina == RE_PAG_MODELOS) {
    // THE TEMPLATE INDEX IS WHAT TRAVELS, not the phrase: that way the same
    // recommendation arrives in Portuguese on one TV and in English on the other.
    if (recomenda_enviar(&item, alvoId, foco, "")) {
      snprintf(aviso, sizeof aviso, i18n("Enviando para %s..."), alvoNome);
    } else {
      snprintf(aviso, sizeof aviso, "%s",
               i18n("Não foi possível enviar. Tente novamente."));
      fecharEm = SDL_GetTicks() + 2200;
    }
    irPara(RE_PAG_CONTATOS);
    return;
  }
  // Amigos.
  if (foco == 0) {
    recomenda_procurar_trakt();
    return;
  }
  if (foco == 1) {
    teclado_abrir("Código do amigo",
                  "Seis letras ou números, como ele te passou.", 6);
    return;
  }
  { int c = foco - 2;
    if (c < 0 || c >= nCtts) return;
    if (confirmandoRemover != c) { confirmandoRemover = c; return; }
    recomenda_remover_contato(ctts[c].id);
    confirmandoRemover = -1;
    recarregarContatos();
    ajustarJanela(); }
}

void recenviar_evento(const SDL_Event *e) {
  SDL_Keycode k;
  if (!aberto) return;
  if (teclado_aberto()) { teclado_evento(e); return; }
  if (e->type != SDL_KEYDOWN) return;
  k = e->key.keysym.sym;
  // Auto-repeat is NEVER a second choice: whoever wants to click twice releases
  // and presses again. Without this, the still-held OK that came from the
  // context menu would pick the first friend in the list on its own.
  if (e->key.repeat && teclaOk(k)) return;
  if (k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE ||
      k == SDLK_DELETE || k == SDLK_LEFT ||
      e->key.keysym.scancode == NV_SCANCODE_BACK) {
    // GOES BACK ONE STEP, and doesn't close the modal: whoever got the friend
    // wrong wants to change friends, not start over from the poster.
    if (confirmandoRemover >= 0) { confirmandoRemover = -1; return; }
    if (pagina == RE_PAG_MODELOS)  { irPara(RE_PAG_CONTATOS); return; }
    if (pagina == RE_PAG_AMIGOS && voltaParaContatos) {
      voltaParaContatos = 0;
      irPara(RE_PAG_CONTATOS);
      return;
    }
    aberto = 0;
    return;
  }
  if (k == SDLK_UP)   { foco--; confirmandoRemover = -1; ajustarJanela(); return; }
  if (k == SDLK_DOWN) { foco++; confirmandoRemover = -1; ajustarJanela(); return; }
  if (teclaOk(k)) { aplicar(); return; }
}

void recenviar_atualizar(float dt, Uint32 agora) {
  int est;
  if (!aberto && anim < 0.002f) { anim = 0.0f; return; }
  anim = ajustes_animacoes_reduzidas()
           ? (aberto ? 1.0f : 0.0f)
           : anim_mola(anim, aberto ? 1.0f : 0.0f, dt, NV_MOLA_TELA);
  teclado_atualizar(dt, agora);
  { int i;
    for (i = 0; i < RE_MAXL; i++)
      focoAnim[i] = ajustes_animacoes_reduzidas()
        ? (aberto && foco == i ? 1.0f : 0.0f)
        : anim_mola(focoAnim[i], aberto && foco == i ? 1.0f : 0.0f,
                    dt, NV_MOLA_FOCO); }
  if (!aberto) return;

  // THE LIST IS REREAD PER FRAME, and not only on opening. The recomenda.c
  // thread probes every 60 s and a friend can join with this screen open — and,
  // more commonly, joins because of the "search on Trakt" or the code that was
  // just typed. It costs a mutex and a memcpy of up to 40 records, only while
  // the modal is up.
  recarregarContatos();

  // THE TYPED CODE BECOMES A REQUEST ONLY WHEN THE KEYBOARD CLOSES, and not on
  // every key: teclado_resultado() is consumed on read, so this block runs once
  // per confirmation.
  { int r = teclado_resultado();
    if (r == TECLADO_PRONTO && !recomenda_vincular(teclado_texto()))
      snprintf(aviso, sizeof aviso, "%s",
               i18n("O código tem 6 letras ou números.")); }

  // THE RESULT COMES FROM recomenda.c's THREAD, not from here: this screen only
  // reads the state and turns it into the short phrase in the footer.
  est = recomenda_vinculo_estado();
  if (est == REC_VINC_INDO) {
    snprintf(aviso, sizeof aviso, "%s", i18n("Procurando esse código..."));
  } else if (est == REC_VINC_OK) {
    const char *nome = recomenda_vinculo_nome();
    snprintf(aviso, sizeof aviso, i18n("%s agora é seu amigo"),
             nome[0] ? nome : i18n("Seu amigo"));
    recomenda_vinculo_limpar();
    recarregarContatos();
  } else if (est == REC_VINC_NAO_ACHOU) {
    snprintf(aviso, sizeof aviso, "%s",
             i18n("Ninguém tem esse código. Confira as 6 letras."));
    recomenda_vinculo_limpar();
  } else if (est == REC_VINC_EU_MESMO) {
    snprintf(aviso, sizeof aviso, "%s", i18n("Esse código é o seu."));
    recomenda_vinculo_limpar();
  } else if (est == REC_VINC_FALHA) {
    snprintf(aviso, sizeof aviso, "%s",
             i18n("Não foi possível adicionar. Tente novamente."));
    recomenda_vinculo_limpar();
  }

  est = recomenda_trakt_estado();
  if (est == REC_TRAKT_INDO) {
    snprintf(aviso, sizeof aviso, "%s", i18n("Procurando no Trakt..."));
  } else if (est == REC_TRAKT_PRONTO) {
    int n = recomenda_trakt_achados();
    if (n > 0) snprintf(aviso, sizeof aviso,
                        i18n("%d amigo(s) do Trakt entraram na lista"), n);
    // THE HONEST PHRASE, and not "nothing found": the reason for zero is not a
    // search failure, it is that nobody he follows has installed the app yet —
    // and that is what he needs to know to go chase the code.
    else snprintf(aviso, sizeof aviso, "%s",
                  i18n("Ninguém que você segue no Trakt usa o Nuvio ainda."));
    recomenda_trakt_limpar();
    recarregarContatos();
  } else if (est == REC_TRAKT_SEM_CONTA) {
    snprintf(aviso, sizeof aviso, "%s",
             i18n("Sem conta do Trakt neste aparelho."));
    recomenda_trakt_limpar();
  }

  est = recomenda_envio_estado();
  if (alvoNome[0] && !fecharEm) {
    if (est == REC_ENVIO_OK) {
      snprintf(aviso, sizeof aviso, i18n("Enviado para %s"), alvoNome);
      fecharEm = agora + 1400;
      recomenda_envio_limpar();
    } else if (est == REC_ENVIO_FALHA) {
      snprintf(aviso, sizeof aviso, "%s",
               i18n("Não foi possível enviar. Tente novamente."));
      fecharEm = agora + 2400;
      recomenda_envio_limpar();
    }
  }
  if (fecharEm && (Sint32)(agora - fecharEm) >= 0) { aberto = 0; fecharEm = 0; }
  ajustarJanela();
}

// --- DESENHO -----------------------------------------------------------------

// Normalized logo from the catalog. An SVG without a rasterizer is treated as
// absent; in that case the typographic title takes the art's place, without
// reserving a hole.
static const char *urlLogoTitulo(void) {
  static char url[512];
  const char *u;
  size_t n;
  if (!temItem || !item.logo[0] || pagina == RE_PAG_AMIGOS) return NULL;
  u = artehero_url_logo_larg(item.logo, RE_LOGO_W);
  if (!u || !u[0]) return NULL;
  n = strlen(u);
  if (n >= sizeof url) return NULL;
  memcpy(url, u, n + 1);
  return url;
}

static void desenhaLogo(const char *url, GLuint tex, float x, float y,
                        const char *fallback, float a) {
  float asp = tex ? tex_aspecto(url) : 0.0f;
  if (!tex || asp <= 0.01f) {
    TxtLinha t = txt_linha_corta(TXT_HEADLINE, fallback, 245, 248, 255, 255,
                                 RE_LOGO_W);
    txt_desenhar_alpha(t, x, y + (RE_LOGO_H - t.h) * 0.5f, a);
    return;
  }
  { float w = RE_LOGO_W, h = w / asp;
    GfxRect r;
    GfxModo modo;
    if (h > RE_LOGO_H) { h = RE_LOGO_H; w = h * asp; }
    r = (GfxRect){ x + (RE_LOGO_W - w) * 0.5f,
                   y + (RE_LOGO_H - h) * 0.5f, w, h };
    modo = tex_marca_escura(url) ? GFX_MARCA : GFX_TEXTO;
    gfx_rect(r, tex, modo, 0, 0, 0, 0, 0.96f, 0.97f, 0.99f, a);
  }
}

// The six code boxes. Centered in `larg` starting from `x`.
static float desenhaCodigo(float x, float y, float larg, float a) {
  const char *cod = recomenda_meu_codigo();
  int i, n = 6;
  float bw = RE_COD_W;
  // LEFT-ALIGNED, like everything else on the card. Centered within the usable
  // width, the block of six boxes was born ~60px to the right of the paragraph
  // that explains it, and in the capture the two fought over one margin.
  if (bw * (float)n + RE_COD_GAP * (float)(n - 1) > larg)
    bw = (larg - RE_COD_GAP * (float)(n - 1)) / (float)n;
  for (i = 0; i < n; i++) {
    GfxRect b = { x, y, bw, RE_COD_H };
    char ch[2];
    // gfx_cor's RADIUS IS A FRACTION OF THE HEIGHT, not pixels. A "14" here would
    // become a 116px-tall pill — and that is how the first version of this
    // feature came out in the photo.
    gfx_cor(b, 14.0f / RE_COD_H, 1.0f, 1.0f, 1.0f, 0.10f * a);
    if ((int)strlen(cod) == n) {
      TxtLinha t;
      ch[0] = cod[i]; ch[1] = 0;
      t = txt_linha(TXT_TITULO2, ch, 246, 248, 255, 255);
      txt_desenhar_alpha(t, b.x + (b.w - t.w) * 0.5f,
                         b.y + (b.h - t.h) * 0.5f, a);
    }
    x += bw + RE_COD_GAP;
  }
  return RE_COD_H;
}

// The contact of row `i` of this page, or NULL when the row is an action.
static const RecContato *contatoDaLinha(int i) {
  if (pagina == RE_PAG_CONTATOS) return (i >= 0 && i < nCtts) ? &ctts[i] : NULL;
  if (pagina == RE_PAG_AMIGOS)   return (i >= 2 && i - 2 < nCtts) ? &ctts[i - 2] : NULL;
  return NULL;
}

// "Seus amigos" (Your friends) header between the two actions and the list, on
// the friends screen (owner, 20/09/2026: "separar com o titulo que sao amigos
// ja adicionados" — separate with the title that they are already-added friends).
#define RE_SECAO 44.0f
static float secaoAntes(int i) {
  return (pagina == RE_PAG_AMIGOS && i == 2 && nCtts > 0) ? RE_SECAO : 0.0f;
}

// THE ROW: the primary button's surface (botao_superficie — rest tinted gray,
// focus in the highlight color with diffuse light behind, pill radius and no
// ring) and the label in the ink it returns. It is only not botao_pilula
// because the friend's row carries their PHOTO, fitted into the pill with 8 px
// of slack.
static void desenhaLinha(float x, float y, const char *rot, float f,
                         float a, const RecContato *c) {
  GfxRect r = { x, y, RE_INTERNO, RE_LINHA };
  float tx = r.x + BOTAO_PAD_X;
  int cor = botao_superficie(r, f, a);
  // FRIEND'S PHOTO (or the initial), as in the Social tab: the row with only the
  // name didn't say who it was.
  if (c) {
    float d = RE_LINHA - 16.0f;
    GfxRect av = { r.x + 8.0f, y + 8.0f, d, d };
    rec_avatar(av, c->avatar, c->nome, c->id, a);
    tx = av.x + d + 18.0f;
  }
  { TxtLinha t = txt_linha_corta(TXT_DET_BOTAO, rot, cor, cor, cor, 255,
                                 r.x + r.w - BOTAO_PAD_X - tx);
    txt_desenhar_alpha(t, tx, y + (RE_LINHA - t.h) * 0.5f, a); }
}

void recenviar_desenhar(Uint32 agora) {
  float a = anim_suave(anim), alt, x, y, cab, cabTopo, hx, hy, hw;
  int i, n, vis;
  GLuint logoTex;
  const char *titulo, *chapeu, *pergunta, *rodape, *logo;
  (void)agora;
  if (anim < 0.01f) return;

  n = nLinhas();
  vis = n < RE_JANELA ? n : RE_JANELA;
  if (vis < 1) vis = 1;
  logo = urlLogoTitulo();
  logoTex = logo ? tex_obter_larg(logo, RE_LOGO_W) : 0;

  // HEADER HEIGHT, per page. The friends one carries the six code boxes and two
  // lines of explanation; the other two carry only the title and the question.
  // A single height would leave a 200px hole in the other two.
  //
  // The logo follows both steps of the send flow, keeping the same frame.
  //
  // 170 WITHOUT LOGO, and not 120: hat + title + meta already reach ~118, and
  // with 120 the question ("Para quem?", To whom?) fell BELOW the first line. In
  // the message step with a logo the friend's name comes before the art, and
  // the stack is ~30 px taller than in the contacts step.
  cabTopo = !logo ? 170.0f
          : pagina == RE_PAG_MODELOS ? RE_LOGO_CAB + 30.0f : RE_LOGO_CAB;
  if (pagina == RE_PAG_AMIGOS)          cab = 162.0f + RE_COD_H + 112.0f;
  else if (pagina == RE_PAG_CONTATOS && nCtts == 0) cab = cabTopo + 116.0f;
  else                                  cab = cabTopo;

  alt = RE_PAD * 2.0f + cab + (float)vis * (RE_LINHA + RE_GAP) - RE_GAP
        + RE_RODAPE;
  { int k; for (k = topo; k < n && k - topo < RE_JANELA; k++) alt += secaoAntes(k); }
  x = (NV_TELA_W - RE_W) * 0.5f;
  y = (NV_TELA_H - alt) * 0.5f;
  y += (1.0f - a) * 40.0f;

  gfx_cor((GfxRect){ 0, 0, NV_TELA_W, NV_TELA_H }, 0.0f, 0, 0, 0, 0.72f * anim);
  // THE POSTER MENU'S FLOATING CARD (ctxmenu.c): same background, 28 px corners
  // by the shorter side and the highlight light coming in from the top corner.
  { GfxRect p = { x, y, RE_W, alt };
    float ar, ag, ab, menor = alt < RE_W ? alt : RE_W, raio = 28.0f / menor;
    ajustes_acento(&ar, &ag, &ab);
    gfx_cor(p, raio, 0.055f, 0.058f, 0.068f, 0.94f * a);
    gfx_luz_canto(p, raio, RE_W * 0.1f, -RE_W * 0.1f, RE_W * 0.65f,
                  ar, ag, ab, 0.22f * a); }

  if (pagina == RE_PAG_AMIGOS) {
    chapeu = "AMIGOS";
    titulo = temItem || voltaParaContatos ? "Adicionar um amigo" : "Seus amigos";
    pergunta = "Seu código";
  } else if (pagina == RE_PAG_CONTATOS) {
    chapeu = "RECOMENDAR A UM AMIGO";
    titulo = item.titulo;
    pergunta = "Para quem?";
  } else {
    chapeu = "RECOMENDAR A UM AMIGO";
    titulo = alvoNome;
    pergunta = "O que dizer?";
  }

  // THE LOGO takes the title's place, not a poster column. On the message screen
  // it comes after the recipient's name to keep the hierarchy.
  hx = x + RE_PAD; hw = RE_INTERNO;
  hy = y + RE_PAD;
  if (!logo) {
    // THE HAT ONLY SURVIVES WHERE THERE IS NO LOGO, and the reason is that it is
    // the REPEATED HALF of the header. "RECOMENDAR A UM AMIGO" (RECOMMEND TO A
    // FRIEND) and "Para quem?" (To whom?) say the same thing — to a friend, to
    // whom — and two lines saying the same thing around the title are what make
    // a card look like a form.
    //
    // OF THE TWO, THE QUESTION IS THE ONE THAT STAYS: it CHANGES between the two
    // steps ("Para quem?" and "O que dizer?", What to say?), so it is the one that
    // says where the person is in the gesture; the hat is the same in both and
    // was already said by the menu item that opened this, one tap back. On the
    // FRIENDS screen it stays, because there is no logo there and "AMIGOS" is
    // the only line that names the screen.
    TxtLinha t = txt_linha(TXT_CAPTION2, chapeu, 174, 178, 188, 255);
    txt_desenhar_alpha(t, hx, hy, a * 0.95f);
    hy += 28.0f;
  }

  if (logo && pagina == RE_PAG_CONTATOS) {
    desenhaLogo(logo, logoTex, hx, hy, item.titulo, a);
    hy += RE_LOGO_H + 8.0f;
    if (item.meta[0]) {
      TxtLinha t = txt_linha_corta(TXT_DET_META2, item.meta, 190, 192, 200,
                                   255, hw);
      txt_desenhar_alpha(t, hx, hy, a * 0.95f);
      hy += t.h + 8.0f;
    }
  } else {
    // In the friend step their name still comes first; the movie's brand takes
    // the next line. Without a logo, the written title is the fallback.
    hy += txt_bloco(TXT_HEADLINE, titulo, 245, 248, 255, hx, hy, hw, 46.0f,
                    a, 2) + 6.0f;
    if (logo) {
      desenhaLogo(logo, logoTex, hx, hy, item.titulo, a);
      hy += RE_LOGO_H + 6.0f;
    }
    // On the FRIENDS screen there is no subtitle: the work's name there answers
    // nothing ("Adicionar um amigo", Add a friend) and pushed "Seu codigo" (Your
    // code) up over the code boxes.
    { const char *sub = pagina == RE_PAG_AMIGOS ? ""
                         : pagina == RE_PAG_CONTATOS ? item.meta
                         : logo ? item.meta : item.titulo;
      if (sub[0]) {
        TxtLinha t = txt_linha_corta(TXT_DET_META2, sub, 190, 192, 200, 255,
                                     hw);
        txt_desenhar_alpha(t, hx, hy, a * 0.95f);
        hy += t.h + 8.0f;
      } }
    // THE QUESTION GOES DOWN NEXT TO THE LIST, and doesn't follow the title's
    // flow. It is the LIST'S LABEL, not the third line of the work's
    // identification: with it stuck to "1994 · 2h22" the two became a gray
    // two-line paragraph and the question lost what it labels. Anchored 50px
    // from the end of the header it sits ~22px from the first row, that is,
    // closer to what it asks about than to what it doesn't ask about.
    //
    // It is a FLOOR, not a position: with a two-line title plus the meta the
    // flow already reaches 182 and takes over. Without the max the text would
    // overlap.
    //
    // IN THE EMPTY STATE IT DOESN'T GO DOWN. There, what occupies the end of the
    // header is the "Nenhum amigo ainda" (No friends yet) block, and the question
    // pushed down touched it at 8px — the two became a single paragraph in the
    // capture. Without the anchor the question stays next to the title and 55px
    // are left up to the block, which is the same breathing room as the other
    // screens.
    //
    // ON THE FRIENDS SCREEN EITHER: there the question ("Seu codigo", Your code)
    // labels the code boxes, which start at 120 px — the anchor put it on top of
    // them.
    if (!(pagina == RE_PAG_CONTATOS && nCtts == 0) && pagina != RE_PAG_AMIGOS) {
      float ancora = y + RE_PAD + cabTopo - 50.0f;
      if (hy < ancora) hy = ancora;
    }
  }
  { TxtLinha t = txt_linha(TXT_DET_META2, pergunta, 150, 154, 163, 255);
    txt_desenhar_alpha(t, hx, hy, a * 0.9f); }

  if (pagina == RE_PAG_AMIGOS) {
    float cy = y + RE_PAD + 120.0f;
    cy += desenhaCodigo(x + RE_PAD, cy, RE_INTERNO, a) + 16.0f;
    // AS A BLOCK for the same reason as the empty state: in English the phrase is
    // longer than in Portuguese, and a cut line loses its end.
    cy += txt_bloco(TXT_CAPTION,
        recomenda_meu_codigo()[0]
          ? "Dite este código ao seu amigo. Ele digita aqui e vocês dois viram contatos."
          // NO CODE YET IS NOT AN ERROR: /v1/eu hasn't answered yet, and that is
          // normal in the first seconds of startup or with the TV offline.
          : "Seu código aparece assim que a TV falar com o serviço.",
        200, 204, 214, x + RE_PAD, cy, RE_INTERNO, 30.0f, a * 0.95f, 2) + 6.0f;
    // THE TRAKT LINE FOLLOWS THE BLOCK, and not a fixed offset: in English the
    // phrase above goes to two lines and the two would overlap.
    { TxtLinha t = txt_linha_corta(TXT_CAPTION2,
          "Amigos do Trakt entram sozinhos quando instalarem o app.",
          160, 164, 175, 255, RE_INTERNO);
      txt_desenhar_alpha(t, x + RE_PAD, cy, a * 0.88f); }
  } else if (pagina == RE_PAG_CONTATOS && nCtts == 0) {
    // THE EMPTY STATE SAYS WHY, and not just "empty". The list is empty because
    // the Trakt link only reaches those who ALREADY use the service — and the old
    // phrase ("Amigos do Trakt entram sozinhos", Trakt friends join by themselves)
    // said the half that makes it look like the application is broken, since
    // they didn't join.
    // AS A BLOCK, and not on one cut line: the phrase has two clauses and the
    // first version came out in the capture ending in "Para os..." — that is, the
    // half that says WHAT TO DO was precisely the one that didn't fit.
    // BELOW THE HEADER AND AT FULL WIDTH, and not in a column: they are two
    // clauses that already used the whole 764px, and squeezed into 634 beside
    // the
    // squeezed into a column they would become three lines — one more than is
    // accepted, that is, the end of the phrase (what to DO) would vanish again.
    // The offsets follow `cabTopo` instead of the hardcoded 120 of before,
    // otherwise the block would cross the header.
    TxtLinha t1 = txt_linha(TXT_CALLOUT, "Nenhum amigo ainda",
                            240, 242, 248, 255);
    txt_desenhar_alpha(t1, x + RE_PAD, y + RE_PAD + cabTopo - 14.0f, a * 0.96f);
    txt_bloco(TXT_CAPTION,
        "Amigos do Trakt entram sozinhos, mas só depois de instalarem o app. Para os outros, troquem o código de 6 letras.",
        190, 194, 204, x + RE_PAD, y + RE_PAD + cabTopo + 26.0f, RE_INTERNO,
        30.0f, a * 0.9f, 2);
  }

  { float extra = 0.0f;
    for (i = topo; i < n && i - topo < RE_JANELA; i++) {
      float by;
      if (secaoAntes(i) > 0.0f) {
        TxtLinha t = txt_linha(TXT_CAPTION2, "Seus amigos", 150, 154, 165, 255);
        extra += secaoAntes(i);
        by = y + RE_PAD + cab + (float)(i - topo) * (RE_LINHA + RE_GAP) + extra;
        txt_desenhar_alpha(t, x + RE_PAD, by - t.h - 10.0f, a * 0.9f);
      } else
        by = y + RE_PAD + cab + (float)(i - topo) * (RE_LINHA + RE_GAP) + extra;
      desenhaLinha(x + RE_PAD, by, rotulo(i), i < RE_MAXL ? focoAnim[i] : 0.0f,
                   a, contatoDaLinha(i));
    } }

  if (aviso[0]) {
    TxtLinha t = txt_linha_corta(TXT_CAPTION, aviso, 214, 218, 228, 255,
                                 RE_INTERNO);
    txt_desenhar_alpha(t, x + RE_PAD, y + alt - RE_PAD - RE_RODAPE + 4.0f,
                       a * 0.95f);
  }
  rodape = pagina == RE_PAG_CONTATOS && !temItem
             ? "↑ ↓ Navegar   OK Selecionar   Voltar Fechar"
             : "↑ ↓ Navegar   OK Selecionar   Voltar Anterior";
  { TxtLinha t = txt_linha(TXT_CAPTION2, rodape, 155, 159, 169, 255);
    txt_desenhar_alpha(t, x + RE_PAD, y + alt - RE_PAD - t.h, a * 0.86f); }

  // The keyboard sits ON TOP of this modal, and not in its place: it is a short
  // question about the screen that remains valid behind it.
  teclado_desenhar(agora);
}
