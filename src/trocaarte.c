// "Trocar arte" (#142). See trocaarte.h for what the screen does and where each
// thumbnail comes from; here live the TMDB thread, the grid and the preview.
#include "trocaarte.h"
#include "arteescolha.h"
#include "artehero.h"
#include "ajustes.h"
#include "descoberta.h"
#include "botoes.h"
#include "gfx.h"
#include "idioma.h"
#include "js.h"
#include "layout.h"
#include "detail.h"
#include "ponteiro.h"
#include "rede.h"
#include "tex_cache.h"
#include "text.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Ceiling per tab. TMDB has a title with 68 backdrops (Um Sonho de Liberdade,
// measured on 09/23); 36 is seven and a half grid rows, more than anyone
// goes through with the controller — and each one is a 300 px texture in the cache.
#define TA_MAX 36
#define TA_TMDB_FUNDOS 28
#define TA_TMDB_LOGOS  16

typedef struct {
  char url[ARTEESC_URL];   // what goes to disk (empty = Automatico)
  char mostra[512];        // what the thumbnail requests (Automatico: the rule)
  char rotulo[40];
} TaCand;

static TaCand cand[2][TA_MAX];
static int nCand[2];
static pthread_mutex_t trava = PTHREAD_MUTEX_INITIALIZER;
static int geracao;          // a thread from an earlier opening doesn't publish here
static int buscando;         // the TMDB thread hasn't responded yet

static int aberto;
static float mola;           // 0..1, entrada e saida
static int aba;              // 0 fundos, 1 logos
static int naAba;            // focus on the tabs row (and not on the grid)
static int foco[2];          // index into cand[aba], not into the visible list
static int topo[2];          // primeira linha visivel da grade
static int okDesceu;
static int mudou;
static Uint32 focoDesde;
static CatItem item;
static char chave[64];
static char escolhido[2][ARTEESC_URL];   // what was in effect on opening
static char previa[512];                 // background already ready on full screen
static char previaLogo[512];             // logo already ready ("" = name only)
static int  previaLogoTem;

// --- grid (1920x1080 layout px) ---------------------------------------
// Five thumbnails per row, two rows visible: 5x304 + 4x24 = 1616 fits
// in the page's 96 margin with room to spare. The first row starts at 628 so the
// top half of the screen stays whole for the preview — and so that what is being
// chosen, the background, is the subject.
#define TA_COLS   5
#define TA_LINHAS 2
#define TA_W      304.0f
#define TA_H      171.0f
#define TA_GAP    24.0f
#define TA_X0     96.0f
#define TA_Y0     628.0f
#define TA_PASSO  (TA_H + 48.0f)

// THE SAME PHOTO at another size counts as a duplicate: the catalog sends the TMDB
// backdrop at w1280 and the /images list comes with the same file.
static void chaveFoto(const char *u, char *k, size_t n) {
  const char *p = u ? strstr(u, "/t/p/") : NULL;
  const char *nome = p ? strchr(p + 5, '/') : NULL;
  snprintf(k, n, "%s", nome ? nome : (u ? u : ""));
}

// Call with the lock.
static int jaTem(int a, const char *url) {
  char k[512], k2[512];
  int i;
  chaveFoto(url, k, sizeof k);
  for (i = 0; i < nCand[a]; i++) {
    chaveFoto(cand[a][i].mostra, k2, sizeof k2);
    if (k2[0] && !strcmp(k, k2)) return 1;
  }
  return 0;
}

// Call with the lock. `url` is what gets saved; `mostra` what the thumbnail requests
// (NULL = the url itself).
static void por(int a, const char *url, const char *mostra, const char *rotulo) {
  TaCand *c;
  if (nCand[a] >= TA_MAX) return;
  if (!mostra) mostra = url;
  if (!mostra || !mostra[0] || strlen(url ? url : "") >= ARTEESC_URL) return;
  if (nCand[a] > 0 && jaTem(a, mostra)) return;
  c = &cand[a][nCand[a]++];
  snprintf(c->url, sizeof c->url, "%s", url ? url : "");
  snprintf(c->mostra, sizeof c->mostra, "%s", mostra);
  snprintf(c->rotulo, sizeof c->rotulo, "%s", rotulo ? rotulo : "");
}

// --- the TMDB thread ----------------------------------------------------------
typedef struct {
  int ger;
  char imdb[32];
  long tmdb;
  int serie;
  char lingua[4];
} TaPedido;

typedef struct { char fp[96]; char iso[8]; double nota; } TaImg;

// Without a language first (it's the photo without lettering, the one that matches our
// logo), then the most voted.
static int cmpFundo(const void *a, const void *b) {
  const TaImg *x = (const TaImg *)a, *y = (const TaImg *)b;
  int sx = x->iso[0] != 0, sy = y->iso[0] != 0;
  if (sx != sy) return sx - sy;
  return x->nota < y->nota ? 1 : x->nota > y->nota ? -1 : 0;
}

static const char *linguaAlvo;
// Logo: the interface language's, then without a language, then English.
static int pesoLogo(const TaImg *x) {
  if (linguaAlvo && !strcmp(x->iso, linguaAlvo)) return 0;
  if (!x->iso[0]) return 1;
  if (!strcmp(x->iso, "en")) return 2;
  return 3;
}
static int cmpLogo(const void *a, const void *b) {
  const TaImg *x = (const TaImg *)a, *y = (const TaImg *)b;
  int px = pesoLogo(x), py = pesoLogo(y);
  if (px != py) return px - py;
  return x->nota < y->nota ? 1 : x->nota > y->nota ? -1 : 0;
}

static int lerImagens(const char *corpo, const char *campo, TaImg *v, int max) {
  const char *p = js_array(corpo, NULL, campo);
  int n = 0;
  while (p && n < max) {
    const char *f = js_fim(p);
    TaImg *m = &v[n];
    memset(m, 0, sizeof *m);
    js_texto(p, f, "file_path", m->fp, sizeof m->fp);
    js_texto(p, f, "iso_639_1", m->iso, sizeof m->iso);
    m->nota = js_num(p, f, "vote_average", 0.0);
    { size_t L = strlen(m->fp);
      // SVG doesn't decode (see artehero_url_logo): out before becoming a
      // thumbnail that fails.
      if (m->fp[0] == '/' && !(L > 4 && !strcmp(m->fp + L - 4, ".svg"))) n++; }
    p = js_prox(f);
  }
  return n;
}

static void *fioTmdb(void *arg) {
  TaPedido *q = (TaPedido *)arg;
  const char *chaveApi = desc_chave_tmdb_reserva();
  char api[512];
  char *resp;
  long id = q->tmdb;
  int serie = q->serie;
  if (!chaveApi[0]) goto fim;
  if (id <= 0 && !strncmp(q->imdb, "tt", 2)) {
    const char *v;
    snprintf(api, sizeof api,
             "https://api.themoviedb.org/3/find/%s?api_key=%s&external_source=imdb_id",
             q->imdb, chaveApi);
    resp = rede_baixar(api, 8);
    if (!resp) goto fim;
    v = js_array(resp, NULL, serie ? "tv_results" : "movie_results");
    if (!v) { v = js_array(resp, NULL, serie ? "movie_results" : "tv_results"); if (v) serie = !serie; }
    if (v) id = (long)js_num(v, js_fim(v), "id", 0.0);
    free(resp);
  }
  if (id <= 0) goto fim;
  // include_image_language applies to both lists: the backdrop without a language
  // (null) is what we want first; the logo in the interface language. English
  // stays as a fallback in both.
  snprintf(api, sizeof api,
           "https://api.themoviedb.org/3/%s/%ld/images?include_image_language=%s%snull,en&api_key=%s",
           serie ? "tv" : "movie", id, q->lingua,
           q->lingua[0] && strcmp(q->lingua, "en") ? "," : "", chaveApi);
  if (!q->lingua[0] || !strcmp(q->lingua, "en"))
    snprintf(api, sizeof api,
             "https://api.themoviedb.org/3/%s/%ld/images?include_image_language=null,en&api_key=%s",
             serie ? "tv" : "movie", id, chaveApi);
  resp = rede_baixar(api, 8);
  if (!resp) goto fim;
  // ON THE HEAP, and not static: closing and reopening quickly leaves TWO threads in flight
  // (the old one only discards the result at the end), and both would write to the same
  // table. ~11 KB per opening.
  { TaImg *fundos = (TaImg *)malloc(64 * sizeof *fundos);
    TaImg *logos = (TaImg *)malloc(40 * sizeof *logos);
    int nf, nl, i;
    if (!fundos || !logos) { free(fundos); free(logos); free(resp); goto fim; }
    nf = lerImagens(resp, "backdrops", fundos, 64);
    nl = lerImagens(resp, "logos", logos, 40);
    free(resp);
    qsort(fundos, (size_t)nf, sizeof *fundos, cmpFundo);
    // qsort doesn't pass context: the language goes via a static, under the lock so
    // two threads don't swap each other's language in the middle of the sort.
    pthread_mutex_lock(&trava);
    linguaAlvo = q->lingua;
    qsort(logos, (size_t)nl, sizeof *logos, cmpLogo);
    linguaAlvo = NULL;
    pthread_mutex_unlock(&trava);
    pthread_mutex_lock(&trava);
    if (q->ger == geracao) {
      char url[256], rot[40];
      for (i = 0; i < nf && i < TA_TMDB_FUNDOS; i++) {
        // w1280 is the CARD size; full screen goes up via quality
        // (artehero_url_escolha_grande) and the thumbnail goes down to w300.
        snprintf(url, sizeof url, "https://image.tmdb.org/t/p/w1280%s", fundos[i].fp);
        if (fundos[i].iso[0]) snprintf(rot, sizeof rot, "TMDB · %.2s", fundos[i].iso);
        else snprintf(rot, sizeof rot, "TMDB");
        { char *c; for (c = rot; *c; c++) if (*c >= 'a' && *c <= 'z') *c -= 32; }
        por(0, url, NULL, rot);
      }
      for (i = 0; i < nl && i < TA_TMDB_LOGOS; i++) {
        snprintf(url, sizeof url, "https://image.tmdb.org/t/p/w500%s", logos[i].fp);
        if (logos[i].iso[0]) snprintf(rot, sizeof rot, "TMDB · %.2s", logos[i].iso);
        else snprintf(rot, sizeof rot, "TMDB");
        { char *c; for (c = rot; *c; c++) if (*c >= 'a' && *c <= 'z') *c -= 32; }
        por(1, url, NULL, rot);
      }
    }
    pthread_mutex_unlock(&trava);
    free(fundos);
    free(logos);
  }
fim:
  pthread_mutex_lock(&trava);
  if (q->ger == geracao) buscando = 0;
  pthread_mutex_unlock(&trava);
  free(q);
  return NULL;
}

// --- abrir / fechar ----------------------------------------------------------
static int ehSerie(void) { return !strcmp(item.tipo, "series"); }

void trocaarte_abrir(const CatItem *it) {
  const char *u;
  char tt[32] = "";
  if (!it) return;
  item = *it;
  artehero_id_escolha(&item, chave, sizeof chave);
  if (!chave[0]) return;
  aberto = 1; aba = 0; naAba = 0; okDesceu = 0; mudou = 0;
  foco[0] = foco[1] = 0; topo[0] = topo[1] = 0;
  previa[0] = previaLogo[0] = 0; previaLogoTem = 0;
  focoDesde = SDL_GetTicks();
  { const char *f = arteesc_fundo(chave), *l = arteesc_logo(chave);
    snprintf(escolhido[0], sizeof escolhido[0], "%s", f ? f : "");
    snprintf(escolhido[1], sizeof escolhido[1], "%s", l ? l : ""); }
  if (!strncmp(item.imdb, "tt", 2)) {
    size_t i = 0;
    while (item.imdb[i] && item.imdb[i] != ':' && i + 1 < sizeof tt) { tt[i] = item.imdb[i]; i++; }
    tt[i] = 0;
  }

  pthread_mutex_lock(&trava);
  geracao++;
  nCand[0] = nCand[1] = 0;
  // AUTOMATICO: what the page would show with no choice at all — the SAME
  // logic as arteDeViva in detail.c, with the choice suspended.
  artehero_escolha_suspender(1);
  u = artehero_url_destaque(&item, ajustes_hero_fonte(), ajustes_hero_arte_diferente());
  if (!u && item.poster[0]) u = item.poster;
  // ALWAYS at position 0, even with no artwork at all (empty thumbnail): it is the only
  // way back to the rule, and escolher() counts on it being there.
  { TaCand *c = &cand[0][nCand[0]++];
    snprintf(c->url, sizeof c->url, "%s", "");
    snprintf(c->mostra, sizeof c->mostra, "%s", u ? u : "");
    snprintf(c->rotulo, sizeof c->rotulo, "%s", "Automático"); }
  { const char *l = item.logo[0] ? artehero_url_logo(item.logo) : NULL;
    // With no logo at all Automatico still exists: the thumbnail shows the written
    // name, which is what the page draws.
    TaCand *c = &cand[1][nCand[1]++];
    snprintf(c->url, sizeof c->url, "%s", "");
    snprintf(c->mostra, sizeof c->mostra, "%s", l ? l : "");
    snprintf(c->rotulo, sizeof c->rotulo, "%s", "Automático"); }
  artehero_escolha_suspender(0);
  // THE CURRENT CHOICE RIGHT AFTER AUTOMATICO: it may have come from a TMDB
  // list that isn't responding today, and reopening the screen to check has
  // to show (and focus) the photo that is in effect. The same photo coming from the thread
  // later falls out as a duplicate.
  if (escolhido[0][0]) por(0, escolhido[0], NULL, "Sua escolha");
  if (escolhido[1][0]) {
    const char *l = artehero_url_logo(escolhido[1]);
    if (l) { char m[512]; snprintf(m, sizeof m, "%s", l); por(1, escolhido[1], m, "Sua escolha"); }
  }

  // SINGLE-SOURCE BACKGROUNDS, in the order of trocaarte.h.
  { static const struct { int fonte; const char *rot; } F[] = {
      { ARTEHERO_CATALOGO, "Catálogo" }, { ARTEHERO_METAHUB, "Metahub" },
      { ARTEHERO_APPLE, "Apple TV" } };
    int i;
    for (i = 0; i < (int)(sizeof F / sizeof *F); i++) {
      u = artehero_url_fonte(&item, F[i].fonte);
      if (u && u[0]) { char copia[512]; snprintf(copia, sizeof copia, "%s", u);
                       por(0, copia, NULL, F[i].rot); }
    } }
  if (item.backdropTmdb[0]) por(0, item.backdropTmdb, NULL, "TMDB");
  // LOGOS: the catalog's (if it isn't the same as Automatico's) and the metahub's.
  if (item.logo[0]) por(1, item.logo, artehero_url_logo(item.logo), "Catálogo");
  if (tt[0]) {
    char m[160];
    snprintf(m, sizeof m, "https://images.metahub.space/logo/medium/%s/img", tt);
    por(1, m, NULL, "Metahub");
  }
  // FOCUS STARTS ON THE CURRENT CHOICE, and not on Automatico: reopening to
  // check mustn't look like the choice was lost.
  { int a, i;
    for (a = 0; a < 2; a++)
      for (i = 1; i < nCand[a]; i++)
        if (escolhido[a][0] && !strcmp(cand[a][i].url, escolhido[a])) foco[a] = i; }
  buscando = 0;
  { TaPedido *q = (TaPedido *)calloc(1, sizeof *q);
    if (q && (tt[0] || item.tmdb > 0)) {
      pthread_t f;
      q->ger = geracao;
      snprintf(q->imdb, sizeof q->imdb, "%s", tt);
      q->tmdb = item.tmdb;
      q->serie = ehSerie();
      snprintf(q->lingua, sizeof q->lingua, "%.2s", desc_tmdb_idioma());
      buscando = 1;
      if (pthread_create(&f, NULL, fioTmdb, q) == 0) pthread_detach(f);
      else { buscando = 0; free(q); }
    } else free(q);
  }
  pthread_mutex_unlock(&trava);
  printf("[arte] trocar arte de %s: %d fundo(s), %d logo(s) antes do TMDB\n",
         chave, nCand[0], nCand[1]);
  fflush(stdout);
}

void trocaarte_fechar(void) {
  if (!aberto) return;
  aberto = 0;
  pthread_mutex_lock(&trava);
  geracao++;             // the thread still in flight discards the result
  buscando = 0;
  pthread_mutex_unlock(&trava);
}

int trocaarte_aberto(void) { return aberto; }
float trocaarte_visivel(void) { return mola; }

int trocaarte_consumir_mudanca(void) { int v = mudou; mudou = 0; return v; }

// --- visible list -----------------------------------------------------------
// The thumbnail that failed (Apple without the title, 404)
// leaves the grid. Automatico never leaves: it is the way back.
static int visiveis(int a, int *v) {
  int i, n = 0;
  for (i = 0; i < nCand[a]; i++) {
    if (i > 0 && tex_falhou(cand[a][i].mostra)) continue;
    v[n++] = i;
  }
  return n;
}
static int posDe(const int *v, int n, int c) {
  int i, melhor = 0;
  for (i = 0; i < n; i++) { if (v[i] == c) return i; if (v[i] < c) melhor = i; }
  return melhor;
}

static const char *urlPrevia(const TaCand *c, int a) {
  if (a == 0) return c->url[0] ? artehero_url_escolha_grande(c->url) : c->mostra;
  return c->mostra;
}

void trocaarte_atualizar(float dt) {
  float alvo = aberto ? 1.0f : 0.0f;
  float passo = dt * 7.0f;
  if (mola < alvo) mola = mola + passo > alvo ? alvo : mola + passo;
  else if (mola > alvo) mola = mola - passo < alvo ? alvo : mola - passo;
  if (!aberto) return;
  pthread_mutex_lock(&trava);
  { int v[TA_MAX], n = visiveis(aba, v), p;
    if (n > 0) {
      p = posDe(v, n, foco[aba]);
      foco[aba] = v[p];
      // The focused row is always the one seen.
      if (p / TA_COLS < topo[aba]) topo[aba] = p / TA_COLS;
      if (p / TA_COLS >= topo[aba] + TA_LINHAS) topo[aba] = p / TA_COLS - TA_LINHAS + 1;
      // PREVIEW: only switches when the focus's large texture is already ready — the
      // page never flashes to empty between one photo and another. Requested only
      // after the focus stops (see trocaarte.h).
      if (SDL_GetTicks() - focoDesde >= 200) {
        const TaCand *c = &cand[aba][foco[aba]];
        const char *u = urlPrevia(c, aba);
        if (aba == 0 && u && u[0]) {
          if (tex_obter_hero(u)) snprintf(previa, sizeof previa, "%s", u);
        } else if (aba == 1) {
          if (!u || !u[0]) { previaLogo[0] = 0; previaLogoTem = 1; }
          else if (tex_obter_larg_qualquer(u, NV_DETW_LOGO_MAXW * 0.62f)) {
            snprintf(previaLogo, sizeof previaLogo, "%s", u); previaLogoTem = 1;
          }
        }
      }
    } }
  pthread_mutex_unlock(&trava);
}

const char *trocaarte_previa_fundo(void) {
  if (!aberto || !previa[0]) return NULL;
  return previa;
}

// --- teclado -----------------------------------------------------------------
static void escolher(void) {
  const TaCand *c = &cand[aba][foco[aba]];
  int m = aba == 0 ? arteesc_definir_fundo(chave, c->url)
                   : arteesc_definir_logo(chave, c->url);
  printf("[arte] %s de %s: %s\n", aba == 0 ? "fundo" : "logo", chave,
         c->url[0] ? c->url : "automatico");
  fflush(stdout);
  if (m) mudou = 1;
  trocaarte_fechar();
}

static void mover(int dx, int dy) {
  int v[TA_MAX], n, p, alvo;
  pthread_mutex_lock(&trava);
  n = visiveis(aba, v);
  p = posDe(v, n, foco[aba]);
  if (naAba) {
    if (dx) {
      int nova = aba + dx;
      if (nova >= 0 && nova <= 1) { aba = nova; previa[0] = 0; focoDesde = SDL_GetTicks(); }
    } else if (dy > 0) naAba = 0;
    pthread_mutex_unlock(&trava);
    return;
  }
  alvo = p;
  if (dx) {
    // Left/right don't change rows: it's a grid, not a strip.
    int col = p % TA_COLS + dx;
    if (col >= 0 && col < TA_COLS && p + dx < n) alvo = p + dx;
  } else if (dy < 0) {
    if (p < TA_COLS) naAba = 1; else alvo = p - TA_COLS;
  } else if (dy > 0) {
    if (p + TA_COLS < n) alvo = p + TA_COLS;
    else if (p / TA_COLS < (n - 1) / TA_COLS) alvo = n - 1;   // ultima linha curta
  }
  if (alvo != p && alvo >= 0 && alvo < n) { foco[aba] = v[alvo]; focoDesde = SDL_GetTicks(); }
  pthread_mutex_unlock(&trava);
}

void trocaarte_evento(const SDL_Event *e) {
  if (!aberto) return;
  if (e->type == SDL_KEYDOWN) {
    SDL_Keycode k = e->key.keysym.sym;
    if (k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE ||
        k == SDLK_DELETE || e->key.keysym.scancode == NV_SCANCODE_BACK) {
      trocaarte_fechar();
      return;
    }
    switch (k) {
      case SDLK_LEFT:  mover(-1, 0); break;
      case SDLK_RIGHT: mover(1, 0); break;
      case SDLK_UP:    mover(0, -1); break;
      case SDLK_DOWN:  mover(0, 1); break;
      case SDLK_RETURN: case SDLK_KP_ENTER: okDesceu = 1; break;
      default: break;
    }
    return;
  }
  // OK ON RELEASE, and only if the PRESS was here: the KEYUP of the OK that opened this
  // screen (in the page's carousel) arrives after it is open and mustn't choose
  // Automatico by itself — the same defect that detail_evento describes.
  if (e->type == SDL_KEYUP && (e->key.keysym.sym == SDLK_RETURN ||
                               e->key.keysym.sym == SDLK_KP_ENTER)) {
    if (!okDesceu) return;
    okDesceu = 0;
    if (naAba) { naAba = 0; return; }
    escolher();
  }
}

// --- ponteiro ----------------------------------------------------------------
static void ponteiroFoco(int a, int b) {
  if (a < 0) { naAba = 1; if (b != aba) { aba = b; previa[0] = 0; } focoDesde = SDL_GetTicks(); return; }
  naAba = 0;
  if (b >= 0 && b < nCand[aba] && foco[aba] != b) { foco[aba] = b; focoDesde = SDL_GetTicks(); }
}

// --- desenho -----------------------------------------------------------------
static void desenhaLogo(const char *u, GfxRect caixa, float a, int esq) {
  GLuint t = u && u[0] ? tex_obter_larg_qualquer(u, caixa.w) : 0;
  float asp, w, h;
  if (!t) {
    TxtLinha l = txt_linha_corta(caixa.w > 400 ? TXT_TITULO2 : TXT_DET_META2,
                                 item.titulo, 255, 255, 255, 255, caixa.w);
    txt_desenhar_alpha(l, esq ? caixa.x : caixa.x + (caixa.w - l.w) * 0.5f,
                       caixa.y + (caixa.h - l.h) * 0.5f, a);
    return;
  }
  asp = tex_aspecto(u);
  if (asp <= 0.0f) asp = 2.5f;
  w = caixa.w; h = w / asp;
  if (h > caixa.h) { h = caixa.h; w = h * asp; }
  gfx_tex_aspect_atual = 0.0f;
  gfx_rect((GfxRect){ esq ? caixa.x : caixa.x + (caixa.w - w) * 0.5f,
                      esq ? caixa.y + caixa.h - h : caixa.y + (caixa.h - h) * 0.5f, w, h },
           t, tex_marca_escura(u) ? GFX_MARCA : GFX_TEXTO, 0, 0, 0, 0.0f, 1, 1, 1, a);
}

static void desenhaAba(GfxRect r, const char *rot, int ativa, int focada, float a) {
  float cr = 0.14f, cg = 0.15f, cb = 0.17f, tinta = 235.0f / 255.0f;
  int c;
  if (focada) { tinta = ajustes_acento_tinta(&cr, &cg, &cb); botao_luz(r, 1.0f, a); }
  else if (ativa) { cr = cg = cb = 0.92f; tinta = 0.06f; }
  gfx_cor(r, NV_RAIO_PILL, cr, cg, cb, a);
  c = (int)(tinta * 255.0f + 0.5f);
  { TxtLinha l = txt_linha(TXT_DET_META2, rot, c, c, c, 255);
    txt_desenhar_alpha(l, r.x + (r.w - l.w) * 0.5f, r.y + (r.h - l.h) * 0.5f, a); }
}

void trocaarte_desenhar(const char *logoPagina) {
  float a = mola;
  int v[TA_MAX], n, i, p;
  if (a <= 0.005f) return;
  ponteiro_camada();
  pthread_mutex_lock(&trava);
  n = visiveis(aba, v);
  p = posDe(v, n, foco[aba]);

  // THE LOGO, where the page would put it: it is half of the "result" being seen.
  { const char *lg = logoPagina;
    if (aba == 1 && previaLogoTem) lg = previaLogo;
    desenhaLogo(lg, (GfxRect){ NV_DETW2_X, 120.0f, 620.0f, 230.0f }, a, 1); }

  // Bottom VEIL: from the middle down the grid needs a dark floor, and the
  // top half stays clean for the preview.
  // The ramp ends OPAQUE just above the header (measured in the capture: the
  // gray caption vanished over a light background with the ramp starting at 360)
  // and the floor continues from there seamlessly.
  gfx_rect((GfxRect){ 0, 200.0f, NV_TELA_W, 340.0f }, 0, GFX_VEU_BAIXO,
           0, 0, 0, 0.0f, 0.035f, 0.038f, 0.045f, a);
  gfx_cor((GfxRect){ 0, 526.0f, NV_TELA_W, NV_TELA_H - 526.0f }, 0.0f,
          0.035f, 0.038f, 0.045f, a);

  // HEADER: title, the two tabs and the controller legend.
  { TxtLinha t = txt_linha(TXT_HEADLINE, "Trocar arte", 245, 248, 255, 255);
    float x = TA_X0, y = 540.0f;
    txt_desenhar_alpha(t, x, y + (52.0f - t.h) * 0.5f, a);
    x += t.w + 36.0f;
    { const char *rot[2] = { i18n("Fundos"), i18n("Logos") };
      int k;
      for (k = 0; k < 2; k++) {
        TxtLinha l = txt_linha(TXT_DET_META2, rot[k], 255, 255, 255, 255);
        GfxRect r = { x, y, l.w + 56.0f, 52.0f };
        desenhaAba(r, rot[k], aba == k, naAba && aba == k, a);
        if (a > 0.3f) ponteiro_alvo(r.x, r.y, r.w, r.h, ponteiroFoco, NULL, -1, k);
        x += r.w + 14.0f;
      } }
    { const char *dica = buscando ? i18n("Buscando mais artes…")
                                  : i18n("OK escolhe  ·  Voltar cancela");
      TxtLinha l = txt_linha(TXT_DET_META2, dica, 170, 174, 184, 255);
      txt_desenhar_alpha(l, NV_TELA_W - 96.0f - l.w, y + (52.0f - l.h) * 0.5f, a * 0.9f); } }

  // GRADE.
  for (i = topo[aba] * TA_COLS; i < n && i < (topo[aba] + TA_LINHAS) * TA_COLS; i++) {
    const TaCand *c = &cand[aba][v[i]];
    int lin = i / TA_COLS - topo[aba], col = i % TA_COLS;
    int focado = !naAba && i == p;
    int vigente = c->url[0] ? !strcmp(c->url, escolhido[aba]) : !escolhido[aba][0];
    GfxRect r = { TA_X0 + col * (TA_W + TA_GAP), TA_Y0 + lin * TA_PASSO, TA_W, TA_H };
    if (focado) {
      float cx = r.x + r.w * 0.5f, cy = r.y + r.h * 0.5f;
      r.w *= 1.06f; r.h *= 1.06f; r.x = cx - r.w * 0.5f; r.y = cy - r.h * 0.5f;
      { float fr, fg, fb; ajustes_acento_tinta(&fr, &fg, &fb);
        botao_luz(r, 1.0f, a);
        gfx_cor((GfxRect){ r.x - 5, r.y - 5, r.w + 10, r.h + 10 }, 17.0f / (r.h + 10.0f), fr, fg, fb, a); }
    }
    if (a > 0.3f) ponteiro_alvo(r.x, r.y, r.w, r.h, ponteiroFoco, NULL, aba, v[i]);
    if (aba == 0) {
      GLuint t = tex_obter_larg(c->mostra, TA_W);
      if (t) {
        gfx_tex_aspect_atual = tex_aspecto(c->mostra);
        gfx_rect(r, t, GFX_CARD, 0, 0, 0, 12.0f / r.h, 0, 0, 0, a);
        gfx_tex_aspect_atual = 0.0f;
      } else gfx_esqueleto(r, 12.0f / r.h, NV_COR_ESQUELETO_R, NV_COR_ESQUELETO_G, NV_COR_ESQUELETO_B, a);
    } else {
      // Logo over a medium-dark gray: flat black makes the dark logo vanish
      // (GFX_MARCA paints white, but the colored PNG doesn't).
      gfx_cor(r, 12.0f / r.h, 0.17f, 0.18f, 0.20f, a);
      desenhaLogo(c->mostra, (GfxRect){ r.x + 28, r.y + 26, r.w - 56, r.h - 52 }, a, 0);
    }
    if (vigente) {
      GfxRect d = { r.x + r.w - 46.0f, r.y + 10.0f, 36.0f, 36.0f };
      // Disc in the highlight color with the check in the INK that contrasts with it: in the
      // default theme the highlight is white, and a white check vanished on the disc.
      float fr, fg, fb, tinta = ajustes_acento_tinta(&fr, &fg, &fb);
      gfx_cor(d, NV_RAIO_PILL, fr, fg, fb, a);
      gfx_icone((GfxRect){ d.x + 8, d.y + 8, 20, 20 }, "check", tinta, tinta, tinta, a);
    }
    { TxtLinha l = txt_linha_corta(TXT_MINI, i18n(c->rotulo), focado ? 245 : 170,
                                   focado ? 248 : 174, focado ? 255 : 184, 255, TA_W);
      txt_desenhar_alpha(l, TA_X0 + col * (TA_W + TA_GAP),
                         TA_Y0 + lin * TA_PASSO + TA_H + 12.0f, a); }
  }
  // More rows below: a discreet arrow, so the grid doesn't seem to end.
  if ((topo[aba] + TA_LINHAS) * TA_COLS < n) {
    TxtLinha l = txt_linha(TXT_MINI, i18n("mais abaixo"), 150, 154, 163, 255);
    txt_desenhar_alpha(l, NV_TELA_W - 96.0f - l.w, TA_Y0 + TA_LINHAS * TA_PASSO - 30.0f, a * 0.8f);
  }
  pthread_mutex_unlock(&trava);
}

// --- teste -------------------------------------------------------------------
void trocaarte_teste_candidato(int a, const char *url, const char *rotulo) {
  if (a < 0 || a > 1) return;
  pthread_mutex_lock(&trava);
  geracao++;          // the real thread, if any, doesn't mix in
  buscando = 0;
  por(a, url, a == 1 ? url : NULL, rotulo);
  pthread_mutex_unlock(&trava);
}

void trocaarte_teste_foco(int a, int pos) {
  int v[TA_MAX], n;
  if (a < 0 || a > 1) return;
  pthread_mutex_lock(&trava);
  if (aba != a) previa[0] = 0;
  aba = a; naAba = 0;
  n = visiveis(a, v);
  if (pos >= 0 && pos < n) foco[a] = v[pos];
  focoDesde = SDL_GetTicks() - 1000;   // the preview doesn't wait for rest
  pthread_mutex_unlock(&trava);
}

int trocaarte_n(int a) { return a >= 0 && a <= 1 ? nCand[a] : 0; }
