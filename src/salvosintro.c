// First-time explainer for "Salvos". See salvosintro.h for the why.
//
// THE QUESTION IN THE MIDDLE OF THE SCREEN — "Onde o + deve salvar?" — is the
// part worth reading before touching anything, because its text was WRITTEN
// AGAINST the mockup.
//
// The mockup (from the sibling tvOS app) describes the "Lista do Nuvio" option
// as "Fica na sua conta e em todo aparelho onde você entrar". In this app that
// WOULD BE A LIE. The account only has a library READ RPC: sync.c calls
// `sync_pull_library` and its comment says, in so many words, that
// `sync_push_library` does not exist and cannot be had for free — a push of the
// local list before the first pull would send a short list and ERASE items on
// the person's other devices (PLANO-CONTA-SYNC.md, section 1.6, rule 2).
//
// So the option exists, works and is useful — it is salvos.c's local list,
// which is what fixes "without Trakt the + saves nothing" —, but the text on
// screen promises exactly what it delivers: it stays on this TV, and what the
// account sends from the phone keeps arriving (that does exist, it is the
// pull). Promising outbound sync would be the same family of defect as the
// "NUVIO" badge hardwired on the Library and the invented "14" rating:
// information that looks like data.
#include "salvosintro.h"
#include "salvos.h"
#include "catalogo.h"
#include "dados.h"
#include "ajustes.h"
#include "gfx.h"
#include "text.h"
#include "tex_cache.h"
#include "anim.h"
#include "layout.h"
#include "idioma.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SI_ARQ "salvos-intro.txt"

// Same footprint as the Salvos panel, on purpose: the card that explains the
// novelty takes the exact place where the novelty will appear. Whoever closes
// the explainer and presses BLUE sees the layer born in the same frame.
#define SI_X        1120.0f
#define SI_W         776.0f
#define SI_Y          24.0f
#define SI_H        1032.0f
#define SI_PAD        44.0f
#define SI_INT      (SI_W - SI_PAD * 2.0f)
// 112 and not 104: with 104 the TWO-line description ended exactly at the
// pill's bottom edge (title at y+14, description at y+52, two lines of 26 =
// y+104). In the TV capture the descenders of the second line touched the
// limit. The one-line option did not show the problem — and that is why it
// slipped through.
#define SI_OPCAO_H   112.0f
#define SI_MINI_W     84.0f
#define SI_MINI_H    126.0f
#define SI_N_MINI      6
#define SI_ABRIR_MS  260.0f
#define SI_FECHAR_MS 150.0f

static int aberto, decidido, foco;
static float entrada, animFoco[2];
// Posters of what is already saved, resolved ONCE on opening. Resolving per
// frame would go back to the catalog 60 times per second to draw six images
// that do not change while the card is up.
//
// THE URL IS COPIED, and not pointed into the CatItem. See the long note in
// salvospainel.c: the catalog's item vector changes block on every
// republication and the old block is freed. Keeping the pointer here brought
// the app down on the TV a few seconds after startup — and only on the TV,
// because on the Mac without an account the catalog was never republished.
static char minis[SI_N_MINI][512];
static int nMinis;

int sintro_aberto(void) { return aberto; }

// Up to six posters of what the person already has saved. The order is the same
// as the panel's: first the local list, then what the catalog marked as
// naLista. With none, the whole block disappears from the card (see the
// drawing) — a row of six gray rectangles saying "Já na sua lista" would be
// worse than not having the row.
static void juntarMinis(void) {
  // THE SAME UNION AS THE PANEL (salvos_uniao): a title with two copies in the
  // catalog ("tt123" and "tt123:1:2") does not become two equal posters here.
  static SalvosEntrada u[SALVOS_MAX + CAT_MAX];
  int i, n = salvos_uniao(u, (int)(sizeof u / sizeof u[0]));
  nMinis = 0;
  for (i = 0; i < n && nMinis < SI_N_MINI; i++) {
    const SalvoItem *s = u[i].local >= 0 ? salvos_item(u[i].local) : NULL;
    const CatItem *c = u[i].local < 0 ? cat_item(u[i].cat) : NULL;
    const char *p = s ? s->poster : (c ? c->poster : "");
    if (p[0]) snprintf(minis[nMinis++], sizeof minis[0], "%s", p);
  }
}

// Saves the mark. Without a writable folder (dados_dir() empty) this is a no-op
// and the card returns on the next startup; that is honest, and the log in
// dados.c already said why there is no folder. Same choice as registro.c.
static void marcarVisto(void) { dados_gravar(SI_ARQ, "1\n"); }

void sintro_primeira_vez(void) {
  char *s;
  if (decidido) return;
  decidido = 1;
  s = dados_ler(SI_ARQ);
  if (s) { free(s); return; }
  // WHOEVER ALREADY CHOSE SIMKL in Ajustes (#110) does not see this card: it only
  // offers Nuvio and Trakt, and OK would write one of the two over the choice.
  if (ajustes_salvos_no_simkl()) return;
  aberto = 1;
  // The focus IS BORN on the option in effect, and not always on the first: the
  // card is a map of where the person is, and starting on another row would make
  // them read that the choice had already changed. Same rule as menu_abrir.
  foco = ajustes_salvos_no_trakt() ? 1 : 0;
  memset(animFoco, 0, sizeof animFoco);
  juntarMinis();
}

void sintro_evento(const SDL_Event *e) {
  SDL_Keycode k;
  if (!aberto || e->type != SDL_KEYDOWN) return;
  k = e->key.keysym.sym;
  if (k == SDLK_DOWN) { if (foco < 1) foco++; return; }
  if (k == SDLK_UP)   { if (foco > 0) foco--; return; }
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) {
    ajustes_definir_salvos_no_trakt(foco == 1);
    aberto = 0;
    marcarVisto();
    return;
  }
  // BACK ALSO ENDS IT, and also saves the mark. A welcome card that reappears on
  // every startup until answered stops being an explanation and becomes an
  // obstacle; whoever dismissed it keeps the setting that was already in effect,
  // and the line in Ajustes › Interface e conta is still there to change it
  // later.
  if (k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE ||
      k == SDLK_DELETE || e->key.keysym.scancode == NV_SCANCODE_BACK) {
    aberto = 0;
    marcarVisto();
  }
}

void sintro_atualizar(float dt, Uint32 agora) {
  int i;
  (void)agora;
  if (!aberto && entrada < 0.002f) { entrada = 0.0f; return; }
  entrada = anim_rampa(entrada, aberto ? 1.0f : 0.0f, dt,
                       aberto ? SI_ABRIR_MS : SI_FECHAR_MS);
  for (i = 0; i < 2; i++) {
    float a = (aberto && i == foco) ? 1.0f : 0.0f;
    animFoco[i] = ajustes_animacoes_reduzidas()
      ? a
      : anim_mola(animFoco[i], a, dt,
                  a > animFoco[i] ? NV_MOLA_FOCO : NV_MOLA_DESFOCO);
  }
}

// THE ILLUSTRATION. There is no SVG renderer in this app (see gfx.h), so
// "figure" means composed primitives: three posters in a fan, each a bit
// lighter than the one behind, and the white disc of the "+" touching the front
// one.
//
// Three rectangles and a disc cost four small-area draws. The math matters:
// gfx.c records that TWO full-screen layers already brought this Mali-G71 down
// to ~40 fps, and this card already pays for a full-screen veil.
// THE BUTTON, DRAWN, beside the sentence that names it.
//
// The name alone is not enough on a TV: "the BLUE button" is a color the person
// looks for among four, and "CANAL +" is a rocker that not everyone associates
// with the word. The drawing answers before the reading — and it is what the
// owner asked for when asking about the notice's image.
//
// Two shapes, because the two buttons do NOT look alike: on the LG it is a
// ROUND, colored key in the row of colors; on the Samsung it is the top half of
// a rectangular rocker. Drawing a blue circle for someone with a One Remote
// would send the person looking for what does not exist on their remote.
void sintro_tecla_atalho(float x, float y, float lado, float a) {
#ifdef __EMSCRIPTEN__
  // Channel rocker: tall rectangle, with the "+" on top and "CH" below — which is
  // the top-to-bottom reading of the button itself.
  GfxRect k = { x, y, lado * 0.78f, lado };
  gfx_cor(k, 0.30f, 0.22f, 0.23f, 0.26f, a);
  gfx_cor((GfxRect){ k.x + 3.0f, k.y + 3.0f, k.w - 6.0f, k.h * 0.5f - 3.0f },
          0.26f, 0.32f, 0.33f, 0.37f, a);
  { TxtLinha t = txt_linha(TXT_CAPTION2, "+", 240, 242, 248, 255);
    txt_desenhar_alpha(t, k.x + (k.w - (float)t.w) * 0.5f,
                       k.y + k.h * 0.25f - (float)t.h * 0.5f, a); }
  { TxtLinha t = txt_linha(TXT_CAPTION2, "CH", 186, 190, 200, 255);
    txt_desenhar_alpha(t, k.x + (k.w - (float)t.w) * 0.5f,
                       k.y + k.h * 0.72f - (float)t.h * 0.5f, a); }
#else
  // LG colored key in the BUTTON'S SHAPE (owner, 23/09/2026: "troca o
  // circulo azul para o formato do botao mesmo, igual e o da Samsung"): on the
  // remote the four color keys are rounded rectangular pills, not discs. Same
  // width `lado` as the old disc, so the text beside it does not change place;
  // pill height, centered on the line.
  float h = lado * 0.56f;
  GfxRect corpo = { x, y + (lado - h) * 0.5f, lado, h };
  GfxRect tecla = { corpo.x + 3.0f, corpo.y + 3.0f, corpo.w - 6.0f, corpo.h - 6.0f };
  gfx_cor(corpo, 0.42f, 0.16f, 0.17f, 0.20f, a);
  gfx_cor(tecla, 0.40f, 0.16f, 0.44f, 0.87f, a);
#endif
}

static void desenhaFigura(float cx, float y, float a) {
  static const float lum[3] = { 0.15f, 0.20f, 0.27f };
  int i;
  // The fan goes from cx-135 to cx+105 and the disc from cx+67 to cx+135: the
  // whole is symmetric about cx, and the disc TOUCHES the front card. In the
  // first version it started at cx+96, after the edge of the last card — in the
  // TV capture the "+" showed up floating in the air, with no visible relation
  // to the stack, and the whole thing pulled to the right.
  for (i = 0; i < 3; i++) {
    float w = 86.0f, h = 124.0f + (float)i * 6.0f;
    GfxRect c = { cx - 126.0f + (float)i * 69.0f, y + (float)(2 - i) * 6.0f, w, h };
    gfx_cor(c, 0.09f, lum[i], lum[i] + 0.004f, lum[i] + 0.014f, a);
  }
  { GfxRect d = { cx + 60.0f, y + 84.0f, 66.0f, 66.0f };
    gfx_cor(d, 0.5f, 0.95f, 0.96f, 0.98f, a);
    gfx_icone((GfxRect){ d.x + 18.0f, d.y + 18.0f, 30.0f, 30.0f },
              "mais", 0.07f, 0.07f, 0.09f, a); }
}

// One of the two destination options. The chosen one in effect stays marked
// EVEN WITHOUT FOCUS: they are two different states and both need to exist,
// otherwise moving the focus erases the indication of which one is in effect —
// the same mistake the detail view's season tabs already made.
static void desenhaOpcao(float x, float y, float f, int vigor,
                         const char *tit, const char *desc, float a) {
  GfxRect r = { x, y, SI_INT, SI_OPCAO_H };
  float lum = vigor ? 0.155f : 0.115f;
  int emFoco = f > 0.5f;
  gfx_cor(r, 0.16f, lum, lum + 0.004f, lum + 0.016f, a);
  // Focus = filled in the highlight color with dark text, no ring (the rule of
  // NV_COR_FOCO in layout.h). What is IN EFFECT and without focus keeps the gray
  // border: it is the "where you are" separate from "where the focus is".
  if (f > 0.01f) { float ar, ag, ab; ajustes_acento(&ar, &ag, &ab);
                   gfx_cor(r, 0.16f, ar, ag, ab, f * a); }
  else if (vigor)
    gfx_rect(r, 0, GFX_ANEL, 0, 1.5f / r.w, 0, 0.16f, 0.55f, 0.56f, 0.60f, a);
  { int c = emFoco ? ajustes_tinta_foco() : 245;
    TxtLinha t = txt_linha_corta(TXT_CALLOUT, tit, c, c + 1, c + 5, 255, SI_INT - 44.0f);
    txt_desenhar_alpha(t, x + 22.0f, y + 14.0f, a); }
  if (emFoco) txt_bloco(TXT_CAPTION, desc, 60, 62, 70, x + 22.0f, y + 50.0f,
                        SI_INT - 44.0f, 25.0f, a * 0.95f, 2);
  else txt_bloco(TXT_CAPTION, desc, 166, 170, 180, x + 22.0f, y + 50.0f,
                 SI_INT - 44.0f, 25.0f, a * 0.95f, 2);
}

void sintro_desenhar(Uint32 agora) {
  float a = anim_suave(entrada), dx, x, y;
  int i;
  (void)agora;
  if (entrada < 0.002f) return;

  gfx_cor((GfxRect){ 0, 0, NV_TELA_W, NV_TELA_H }, 0.0f, 0, 0, 0, 0.66f * entrada);

  dx = (1.0f - a) * (NV_TELA_W - SI_X);
  x = SI_X + dx + SI_PAD;
  { GfxRect p = { SI_X + dx, SI_Y, SI_W, SI_H };
    gfx_cor(p, 0.035f, 0.075f, 0.078f, 0.088f, 0.98f * a); }
  gfx_recorte(SI_X + dx, SI_Y, SI_W, SI_H);

  // In the mockup the place of this label is the name of the title open behind
  // the card. Here the explainer is born on the HOME, not over a title — and
  // there is no name to borrow. So the label says what it really is.
  { TxtLinha t = txt_linha(TXT_CAPTION2, "NOVO NO NUVIO", 150, 154, 165, 255);
    txt_desenhar_alpha(t, x, SI_Y + 38.0f, a * 0.92f); }
  { TxtLinha t = txt_linha(TXT_TITULO2, "Salvando com +", 246, 247, 252, 255);
    txt_desenhar_alpha(t, x, SI_Y + 70.0f, a); }

  y = SI_Y + 152.0f;
  desenhaFigura(SI_X + dx + SI_W * 0.5f, y, a);
  y += 160.0f;

  y += txt_bloco(TXT_CAPTION,
        "+ põe um título na sua lista para você achar de novo sem procurar. "
        "Ele não marca nada como assistido.",
        196, 200, 210, x, y, SI_INT, 30.0f, a * 0.95f, 3);
  y += 24.0f;

  // WHICH KEY REOPENS THE LIST — and it is NOT THE SAME on the two devices.
  //
  // Without this line the explainer taught how to save and not how to find: the
  // person saved and was left not knowing how to see what they saved. It was the
  // owner who noticed.
  //
  // On the LG it is BLUE, which is a real button on the remote. On Tizen it
  // cannot be: the new One Remotes have no row of colors and reaching blue
  // requires opening the color bar through the number button. There it is
  // CHANNEL +, which is physical on every Samsung remote (see
  // tools/tizen-shell.html).
  //
  // A COMPILE-time choice because each build serves only one target — deciding
  // at runtime would require asking the device something it cannot answer.
  // The button on the LEFT and the text indented beside it: the two form a
  // single line, and the eye catches the drawing before reading the sentence.
  //
  // THE SENTENCE IS SHORT ON PURPOSE. Indented by `rec` to make room for the
  // drawing, it loses 62 px of width; with the long wording ("do controle abre
  // sua lista a qualquer momento") it started to break into two lines and
  // pushed EVERYTHING 30 px down — in the TV capture the footer hint fell onto
  // the Trakt pill and the Ajustes line came out cut off by the card's edge.
  { const float lado = 46.0f, rec = 62.0f;
    float alturaTexto;
    sintro_tecla_atalho(x, y - 2.0f, lado, a);
    alturaTexto = txt_bloco(TXT_CAPTION,
#ifdef __EMSCRIPTEN__
          "Depois, o botão CANAL + abre sua lista quando quiser.",
#else
          "Depois, o botão AZUL abre sua lista quando quiser.",
#endif
          196, 200, 210, x + rec, y, SI_INT - rec, 30.0f, a * 0.95f, 2);
    // WHOEVER DECIDES IS THE LARGER OF THE TWO. `y` is an absolute coordinate, so
    // the calculation is about the HEIGHT this line occupies — the button has
    // `lado`, the text has whatever txt_bloco returned. Comparing `y` with 46
    // (my first reflex) tests the position on screen, not the height, and would
    // let the next block rise over the drawing.
    y += alturaTexto > lado ? alturaTexto : lado; }
  y += 24.0f;

  // The block of posters ONLY EXISTS if there is a poster. See juntarMinis.
  if (nMinis > 0) {
    float px = x, passo = (SI_INT - SI_MINI_W) / (float)(SI_N_MINI - 1);
    { TxtLinha t = txt_linha(TXT_CAPTION2, "Já na sua lista", 150, 154, 165, 255);
      txt_desenhar_alpha(t, x, y, a * 0.9f); }
    y += 30.0f;
    for (i = 0; i < nMinis; i++) {
      GfxRect r = { px, y, SI_MINI_W, SI_MINI_H };
      GLuint tex = tex_obter(minis[i]);
      if (tex) {
        gfx_tex_aspect_atual = tex_aspecto(minis[i]);
        gfx_rect(r, tex, GFX_CARD, 0.0f, 0.0f, 0.0f, 0.08f, 0, 0, 0, a);
        gfx_tex_aspect_atual = 0.0f;
      } else {
        gfx_cor(r, 0.08f, NV_COR_ESQUELETO_R, NV_COR_ESQUELETO_G,
                NV_COR_ESQUELETO_B, a);
      }
      px += passo;
    }
    y += SI_MINI_H + 30.0f;
  }

  { TxtLinha t = txt_linha(TXT_CAPTION2, "Onde o + deve salvar?", 150, 154, 165, 255);
    txt_desenhar_alpha(t, x, y, a * 0.9f); }
  y += 36.0f;

  desenhaOpcao(x, y, animFoco[0], !ajustes_salvos_no_trakt(),
               "Lista do Nuvio",
               "Fica guardada nesta TV. O que você salvar no celular continua "
               "chegando aqui pela sua conta.", a);
  y += SI_OPCAO_H + 12.0f;
  desenhaOpcao(x, y, animFoco[1], ajustes_salvos_no_trakt(),
               "Watchlist do Trakt",
               "Aparece também nos apps e no site que leem essa conta.", a);

  { TxtLinha t = txt_linha_corta(TXT_CAPTION,
        "Você pode mudar isso depois em Ajustes › Interface e conta.",
        144, 148, 158, 255, SI_INT);
    txt_desenhar_alpha(t, x, SI_Y + SI_H - 84.0f, a * 0.85f); }
  { TxtLinha t = txt_linha(TXT_CAPTION2, "↑ ↓ Escolher   ·   OK Confirmar",
                           132, 136, 146, 255);
    txt_desenhar_alpha(t, x, SI_Y + SI_H - 52.0f, a * 0.8f); }

  gfx_sem_recorte();
}
