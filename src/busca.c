// Search for TV: compact, uniform keyboard on the left, recommendations in a
// grid on the right when the query is empty. The own keyboard is necessary
// because the SDL version does not open a system keyboard.
#include "busca.h"
#include "arteausente.h"
#include "ajustes.h"
#include "idioma.h"
#include "gfx.h"
#include "text.h"
#include "tex_cache.h"
#include "focus.h"
#include "teclado.h"
#include "anim.h"
#include "revela.h"
#include "layout.h"
#include "ajustes.h"
#include "catalogo.h"
#include "descoberta.h"
#include "discover.h"
#include "buscasrec.h"
#include "cartaorot.h"
#include "disponivel.h"
#ifndef NV_BUSCA_EXPANDE
#define NV_BUSCA_EXPANDE 0
#endif
#include "botoes.h"
#include "ponteiro.h"
#include <string.h>
#include <stdio.h>

// Search header in the same column as the keyboard.
#define BU_HEAD_Y     190.0f
#define BU_HEAD_H      66.0f
#define BU_DIR       (NV_TELA_W - NV_CONTENT_PAD)   // 1816
#define BU_CAMPO_PADX 28.0f

// --- Teclado (divergencia deliberada; ver o topo) ----------------------------
#define BU_TECLA_W     70.0f
#define BU_TECLA_H     56.0f
#define BU_TECLA_GAP    5.0f
#define BU_KB_COLS      6
#define BU_KB_FILEIRAS  7            // space/delete/clear + 6 rows of letters
#define BU_KB_PASSO   (BU_TECLA_H + BU_TECLA_GAP)
#define BU_KB_W       (BU_KB_COLS * BU_TECLA_W + (BU_KB_COLS - 1) * BU_TECLA_GAP)
#define BU_KB_Y       280.0f
// Growth of the focused key. Smaller than the poster's on purpose: the key is
// small and an immediate neighbor of the others, and with 14% it invades the 12px gap.
#define BU_TECLA_ESCALA 0.015f
#define BU_TECLA_RAIO   0.08f
#define BU_MAX_CONSULTA 48

// --- Result rows (web geometry) ----------------------------------------------
#define BU_RES_X       (BU_KB_X + BU_KB_W + 50.0f)
#define BU_RES_Y       280.0f
#define BU_RES_AREA_H  (NV_TELA_H - NV_MARGEM_Y - BU_RES_Y)
// 32 fixed, and not FOCUS_MAX_FILEIRAS: that ceiling went up so the Library's grid
// fits whole, and the search does not need more rows because of that.
#define BU_MAX_FILEIRAS 32
#define BU_MAX_POR_FIL  12

// The keyboard (and everything to its right, which comes from BU_KB_X) starts from the same x as
// the home: 104 collapsed, 248 with the fixed rail. It was NV_CONTENT_PAD hardcoded, and with the
// rail pinned the first column of keys stayed under it (26/09). The
// result rows only lose width — they already scroll horizontally.
#define BU_KB_X        ajustes_conteudo_x()

// --- Recent searches (empty field; rules in buscasrec.h) ----------------------
// Pills of 56 (the height of the SECONDARY in botoes.h and of the Library pills)
// with the TXT_DET_BOTAO 25/500 text of the buttons: at 3 m it is the smallest size this
// app uses in a control, and the term is a control, not a caption. They run in ROWS
// that wrap at the right edge (BU_DIR), because ten terms of free size do not
// fit in a scrollable row without hiding the "Limpar" at the end.
//   title "Buscas recentes" TXT_TITULO3 at BU_RES_Y (the top of the result
//   rows, so the screen does not jump when the first letter goes in);
//   pills from +84, vertical step 56 + 20, horizontal gap 16.
#define BU_REC_Y       (BU_RES_Y + 84.0f)
#define BU_REC_H       BOTAO_H_SECUNDARIO
#define BU_REC_PADX    BOTAO_PAD_X2
#define BU_REC_GAP     BOTAO_GAP
#define BU_REC_LINHA   (BU_REC_H + 20.0f)
#define BU_REC_ITENS   (BUSCASREC_MAX + 1)   // termos + "Limpar"

// --- Estado ------------------------------------------------------------------
static Foco  focoKb;
static Foco  focoRes;
// 0 = teclado, 1 = resultados, 2 = buscas recentes, 3 = Descobrir, 4 = atalhos.
static int   painel = 0;
static int   focoAtalho = 0;
static const char *atalhosBusca[] = {
  "Para você", "Séries", "Comédias", "Ação", "Terror", "Documentários"
};
#define BU_ATALHOS_N ((int)(sizeof atalhosBusca / sizeof atalhosBusca[0]))
static char  consulta[BU_MAX_CONSULTA];
static int   nConsulta = 0;
static char consultaFiltrada[BU_MAX_CONSULTA];
// Results grouped by CATALOG, as on the web: one row per catalog that
// had at least one matching title. We keep indices of the global catalog.
static struct {
  const char *titulo;      // nome do catalogo ("Top 100 Today - Filme")
  const char *origem;      // "from <addon>"; empty when unknown
  int itens[BU_MAX_POR_FIL];
  int n;
} fil[BU_MAX_FILEIRAS];
static int nFil = 0;
static int sair = 0;
static int pedido = -1;             // indice de catalogo escolhido, -1 = nenhum
static float animTecla[BU_KB_FILEIRAS][BU_KB_COLS];
static float animRes[BU_MAX_FILEIRAS][BU_MAX_POR_FIL];
// The poster only asks for the large backdrop after focus rests. When switching
// results, it closes immediately so as not to show the previous title's art.
static int expFileira = -1, expColuna = -1, expItem = -1;
static Uint32 expDesde;
static float expAbre;
// Arriving art and focus light, the same as the home's (revela.h).
static RevelaArte  revRes[BU_MAX_FILEIRAS][BU_MAX_POR_FIL];
static RevelaVarre revVarre = { -1, 0, 0 };
static float scrollY = 0.0f, scrollAlvo = 0.0f;
static float scrollX[BU_MAX_FILEIRAS];
// Speed of the scroll's 2nd-order spring (anim_mola2): soft start and
// exponential tail, the SAME curve the home measures. The 1st-order one that was
// here started at maximum speed and the first frame already jumped 12%.
static float velY = 0.0f, velX[BU_MAX_FILEIRAS];
static float animCampo = 0.0f;
static HomeItem itemFoco;
static int   temItemFoco = 0;
static GfxRect rectRes[BU_MAX_FILEIRAS][BU_MAX_POR_FIL];

// Recent searches. focoRec goes from 0 to n (n = the "Limpar"). recRect/recLin are
// filled by the DRAWING (the width of each pill depends on the rasterized
// text) and read by navigation: up/down look for the pill of closest x
// in the neighboring row, and that is only known with the real geometry.
static int     focoRec = 0;
static float   animRec[BU_REC_ITENS];
static GfxRect recRect[BU_REC_ITENS];
static int     recLin[BU_REC_ITENS];
static int     nRecLayout = 0;
// Long press on the pill: the time runs from KEYDOWN and the removal FIRES in
// busca_atualizar when crossing NV_HOLD_MS, with the finger still on the button — as in
// the guide (guia.c). Waiting for KEYUP would leave the owner holding without knowing whether it
// can be released yet. okLongo makes that press's KEYUP not also become a
// short OK.
static int     okPress = 0, okLongo = 0;
static Uint32  okDesde = 0;

static const int KB_COLUNAS[BU_KB_FILEIRAS] = { 3, 6, 6, 6, 6, 6, 6 };
// Lowercase as on the device: the field shows what was typed, and an uppercase query
// reads like a shout. The comparison ignores case anyway.
//
// THE ALPHABET LIVES IN teclado.c since the typing modal exists. It
// was written here, and this file was the reference that the recommendations
// server cites to say that the pairing code is `a-z0-9`
// (servidor/recomendacoes/src/index.js) — with two copies, the second one to
// gain a letter would leave a code untypable on one of the two screens.
#define TECLAS (teclado_alfabeto())   // 36 = 6 fileiras x 6 colunas

// --- Normalization -----------------------------------------------------------
// Folds an accented Latin letter (second byte of a UTF-8 sequence started
// by 0xC3) into the corresponding ASCII letter. Without this, searching "fundacao" does not find
// "Fundação" — the screen's most obvious use case, since nobody types cedilla
// on a D-pad keyboard.
static char dobraLatina(unsigned char segundo) {
  unsigned cp = (unsigned)segundo + 0x40u;
  if (cp >= 0xC0 && cp <= 0xDE && cp != 0xD7) cp += 0x20;
  if (cp >= 0xE0 && cp <= 0xE6) return 'a';
  if (cp == 0xE7)               return 'c';
  if (cp >= 0xE8 && cp <= 0xEB) return 'e';
  if (cp >= 0xEC && cp <= 0xEF) return 'i';
  if (cp == 0xF0)               return 'd';
  if (cp == 0xF1)               return 'n';
  if ((cp >= 0xF2 && cp <= 0xF6) || cp == 0xF8) return 'o';
  if (cp >= 0xF9 && cp <= 0xFC) return 'u';
  if (cp == 0xFD || cp == 0xFF) return 'y';
  return ' ';
}

static void normalizar(const char *s, char *destino, size_t tam) {
  size_t k = 0;
  const unsigned char *p = (const unsigned char *)s;
  while (*p && k + 1 < tam) {
    unsigned char c = *p++;
    char saida;
    if (c < 0x80) {
      saida = (c >= 'A' && c <= 'Z') ? (char)(c + 32) : (char)c;
    } else if (c == 0xC3 && *p) {
      saida = dobraLatina(*p++);
    } else {
      while ((*p & 0xC0) == 0x80) p++;
      saida = ' ';
    }
    destino[k++] = saida;
  }
  destino[k] = 0;
}

// --- Filter ------------------------------------------------------------------
// One row per CATALOG, exactly as the web builds `.search-results-row`.
// Before this was a flat list of the whole collection, which lost the information of
// WHERE each result was found — and that is the information the "from
// <addon>" subtitle shows.
static void refiltrar(void) {
  char alvo[BU_MAX_CONSULTA * 2];
  int anterior = -1, mesmaConsulta = !strcmp(consultaFiltrada, consulta);
  if (mesmaConsulta && painel == 1 && focoRes.fileira < nFil &&
      focoRes.coluna < fil[focoRes.fileira].n)
    anterior = fil[focoRes.fileira].itens[focoRes.coluna];
  snprintf(consultaFiltrada, sizeof consultaFiltrada, "%s", consulta);
  normalizar(consulta, alvo, sizeof alvo);
  nFil = 0;
  // Fewer than 2 characters = empty state, as on the web ("Type at least 2
  // characters"). Searching with one letter returns the whole collection and does not help.
  // Only drops the RESULTS panel: the recent searches one lives precisely
  // with the empty field.
  if ((int)strlen(alvo) < 2) { if (painel == 1) painel = 0; return; }

  // NETWORK SEARCH. The screen only filtered what was already in memory — the ~12
  // first rows of each home catalog — so any title outside
  // that simply did not exist for the search. Fires and returns right away; the
  // result appears by itself when it arrives, because refiltering runs on every
  // key and desc_busca_n only answers for the current term.
  desc_buscar(alvo);

  // ONE ROW PER QUERIED CATALOG, with the origin below — same as the web,
  // which builds a `.search-results-row` per catalog instead of a single list.
  //
  // Before, only Cinemeta was queried and everything fell into a "Resultados da
  // busca" row. With ten targets in a single list the owner had no way to know where
  // anything came from, and the slow addon's results seemed never to arrive (they did;
  // they were at the end of a 12-item row already full of Cinemeta).
  //
  // The items go into the global catalog via cat_acrescentar_lote because the screen
  // opens a title by catalog INDEX — a result that lived only here would
  // not be openable.
  { int alvoIdx, nAlvos = desc_busca_n_alvos();
    for (alvoIdx = 0; alvoIdx < nAlvos && nFil < BU_MAX_FILEIRAS; alvoIdx++) {
      int nRem = desc_busca_alvo_n(alvoIdx, alvo), i;
      // TWO STEPS, and the separation is the fix: first gathers those that are not yet
      // in the catalog, then appends ALL in a single block swap.
      //
      // Before it was cat_acrescentar per result, and each call copies the
      // whole catalog: with 300 titles, ~2.3 MB per copy, up to 40 times, on the
      // DRAWING thread, on every key typed. The search stuttered because of that.
      CatItem novos[BU_MAX_POR_FIL];
      int idxNovos[BU_MAX_POR_FIL];
      int achou = 0, nNovos = 0;
      int posNovo[BU_MAX_POR_FIL];   // where each new one goes in fil[].itens
      if (nRem <= 0) continue;
      for (i = 0; i < nRem && achou < BU_MAX_POR_FIL; i++) {
        CatItem it;
        int idx;
        if (!desc_busca_alvo_item(alvoIdx, i, &it)) continue;
        // Already in the catalog? Reuses the index instead of duplicating the card.
        idx = it.imdb[0] ? cat_indice_por_imdb(it.imdb) : -1;
        if (idx >= 0) {
          fil[nFil].itens[achou++] = idx;
        } else if (nNovos < BU_MAX_POR_FIL) {
          novos[nNovos] = it;
          posNovo[nNovos] = achou++;   // reserves the place; the index comes later
          nNovos++;
        }
      }
      if (nNovos > 0) {
        int entraram = cat_acrescentar_lote(novos, nNovos, idxNovos);
        for (i = 0; i < nNovos; i++)
          fil[nFil].itens[posNovo[i]] = (i < entraram) ? idxNovos[i] : -1;
        // What did not fit (catalog at the ceiling) becomes -1 and is COMPACTED out.
        // Just decreasing the count would leave holes in the MIDDLE of the row, and the card
        // of the hole would point to the wrong item — worse than a card missing.
        if (entraram < nNovos) {
          int r = 0, w = 0;
          for (r = 0; r < achou; r++)
            if (fil[nFil].itens[r] >= 0) fil[nFil].itens[w++] = fil[nFil].itens[r];
          achou = w;
        }
      }
      if (achou > 0) {
        fil[nFil].titulo = desc_busca_alvo_titulo(alvoIdx);
        fil[nFil].origem = desc_busca_alvo_addon(alvoIdx);
        fil[nFil].n = achou;
        nFil++;
      }
    } }

  // The search queries the addon's searchable catalogs. Filtering the rows
  // already loaded on the Home added "Continuar assistindo" and other local
  // rows before the response, hiding the manifest's Movie/Series separation.

  int cols[BU_MAX_FILEIRAS];
  for (int i = 0; i < nFil; i++) cols[i] = fil[i].n;
  focus_iniciar(&focoRes, nFil > 0 ? nFil : 1, nFil > 0 ? cols : (int[]){ 1 });
  if (anterior >= 0) {
    int encontrado = 0;
    for (int r = 0; r < nFil && !encontrado; r++)
      for (int c = 0; c < fil[r].n; c++)
        if (fil[r].itens[c] == anterior) {
          focoRes.fileira = r; focoRes.coluna = c;
          focoRes.colunaLembrada[r] = c;
          encontrado = 1; break;
        }
  }
  if (nFil == 0) painel = 0;
  if (painel != 1 || focoRes.fileira >= nFil ||
      focoRes.coluna >= fil[focoRes.fileira].n ||
      fil[focoRes.fileira].itens[focoRes.coluna] != expItem) {
    expFileira = expColuna = expItem = -1;
    expDesde = 0; expAbre = 0;
  }
  memset(animRes, 0, sizeof animRes); memset(revRes, 0, sizeof revRes);
  if (!mesmaConsulta) {
    memset(scrollX, 0, sizeof scrollX); memset(velX, 0, sizeof velX);
    scrollY = scrollAlvo = 0.0f; velY = 0.0f;
  }
}

// --- Recent searches --------------------------------------------------------
// WHEN A SEARCH COUNTS AS DONE. Not on every letter: refiltering runs per
// key, and saving there would fill the list with "ma", "mat", "matr". It counts when the
// owner SHOWS that the search worked — entered the results, opened a title,
// left the screen or cleared the field with results on screen (saw and gave up; what
// they saw is still what they searched for), or redid it via the pill. The limit of 2
// characters and the dedupe stay in buscasrec.c.
static void registrarConsulta(void) {
  if (nConsulta >= 2 && nFil > 0) buscasrec_registrar(consulta);
}

static int recentesVisiveis(void) { return nConsulta == 0 && buscasrec_n() > 0; }

static void recentesAjustarFoco(void) {
  int n = buscasrec_n();
  if (focoRec > n) focoRec = n;
  if (focoRec < 0) focoRec = 0;
  if (n == 0 && painel == 2) painel = 0;
}

// Entering the list from the keyboard: the pill of the row closest, in height,
// to the focused key — the same continuity that the keyboard->results bridge has.
// With no geometry yet (first frame), the first pill.
static void recentesEntrar(void) {
  float ky = BU_KB_Y + focoKb.fileira * BU_KB_PASSO + BU_TECLA_H * 0.5f;
  float melhor = 1e9f;
  int i;
  painel = 2;
  focoRec = 0;
  for (i = 0; i < nRecLayout; i++) {
    float d = recRect[i].y + recRect[i].h * 0.5f - ky;
    if (d < 0) d = -d;
    if (d < melhor - 0.5f) { melhor = d; focoRec = i; }
  }
  recentesAjustarFoco();
}

// Up/down: the pill of the neighboring row whose x CENTER is closest.
static void recentesVertical(int dy) {
  int alvoLin, i, melhorI = -1;
  float cx, melhor = 1e9f;
  if (focoRec >= nRecLayout) return;
  alvoLin = recLin[focoRec] + dy;
  cx = recRect[focoRec].x + recRect[focoRec].w * 0.5f;
  for (i = 0; i < nRecLayout; i++) {
    float d;
    if (recLin[i] != alvoLin) continue;
    d = recRect[i].x + recRect[i].w * 0.5f - cx;
    if (d < 0) d = -d;
    if (d < melhor) { melhor = d; melhorI = i; }
  }
  if (melhorI >= 0) focoRec = melhorI;
}

// Short OK: redoes the search with the term (and it goes to the top), or, on
// "Limpar", clears everything. Focus returns to the KEYBOARD after redoing: the
// results arrive from the network next and the -> bridge is the same as always;
// leaving focus on a list that just vanished would put it nowhere.
static void recentesAcionar(void) {
  int n = buscasrec_n();
  if (focoRec >= n) { buscasrec_limpar(); recentesAjustarFoco(); return; }
  snprintf(consulta, sizeof consulta, "%s", buscasrec_termo(focoRec));
  nConsulta = (int)strlen(consulta);
  buscasrec_registrar(consulta);
  painel = 0;
  refiltrar();
}

// Long press: removes the focused term; on "Limpar", the same as the short OK.
static void recentesRemover(void) {
  if (focoRec >= buscasrec_n()) buscasrec_limpar();
  else buscasrec_remover(focoRec);
  recentesAjustarFoco();
}

// --- Teclas ------------------------------------------------------------------
static void aplicarTecla(void) {
  if (focoKb.fileira > 0) {
    int k = (focoKb.fileira - 1) * BU_KB_COLS + focoKb.coluna;
    if (nConsulta + 1 < BU_MAX_CONSULTA) consulta[nConsulta++] = TECLAS[k];
  } else if (focoKb.coluna == 0) {
    // a space at the beginning does not go in: it does not change the filter and only accumulates junk in the field
    if (nConsulta > 0 && nConsulta + 1 < BU_MAX_CONSULTA) consulta[nConsulta++] = ' ';
  } else if (focoKb.coluna == 1) {
    if (nConsulta > 0) nConsulta--;
  } else {
    registrarConsulta();
    nConsulta = 0;
  }
  consulta[nConsulta] = 0;
  refiltrar();
}

static GfxRect retanguloTecla(int fileira, int coluna) {
  GfxRect r;
  r.y = BU_KB_Y + fileira * BU_KB_PASSO;
  r.h = BU_TECLA_H;
  if (fileira > 0) {
    r.x = BU_KB_X + coluna * (BU_TECLA_W + BU_TECLA_GAP);
    r.w = BU_TECLA_W;
  } else {
    r.w = (BU_KB_W - 2 * BU_TECLA_GAP) / 3;
    r.x = BU_KB_X + coluna * (r.w + BU_TECLA_GAP);
  }
  return r;
}

// --- Ciclo de vida -----------------------------------------------------------
int busca_iniciar(void) {
  focus_iniciar(&focoKb, BU_KB_FILEIRAS, KB_COLUNAS);
  focoKb.fileira = 1;
  discover_iniciar();
  painel = 0; sair = 0; pedido = -1;
  focoAtalho = 0;
  nConsulta = 0; consulta[0] = 0;
  consultaFiltrada[0] = 0;
  scrollY = scrollAlvo = 0.0f; velY = 0.0f;
  animCampo = 0.0f;
  temItemFoco = 0;
  expFileira = expColuna = expItem = -1; expDesde = 0; expAbre = 0;
  memset(animTecla, 0, sizeof animTecla);
  memset(animRes, 0, sizeof animRes); memset(revRes, 0, sizeof revRes);
  memset(scrollX, 0, sizeof scrollX); memset(velX, 0, sizeof velX);
  memset(animRec, 0, sizeof animRec);
  focoRec = 0; nRecLayout = 0;
  okPress = okLongo = 0; okDesde = 0;
  refiltrar();
  return 1;
}

void busca_encerrar(void) { temItemFoco = 0; }
int  busca_quer_sair(void) { int v = sair; sair = 0; return v; }

int busca_pediu_abrir(int *indiceCatalogo) {
  if (discover_pediu_abrir(indiceCatalogo)) return 1;
  if (pedido < 0) return 0;
  if (indiceCatalogo) *indiceCatalogo = pedido;
  pedido = -1;
  return 1;
}

int busca_item_focado(HomeItem *out) {
  if (painel == 3 || !temItemFoco || !out) return 0;
  *out = itemFoco;
  return 1;
}

// The Magic Remote changes focus on the mouse event, before the next draw.
// Updating the HomeItem here too keeps OK from opening the card that was
// selected in the previous frame when the user clicks on another poster.
static void ponteiroResultadoFocar(int r, int c) {
  const CatItem *ci;
  int idx;
  if (r < 0 || r >= nFil || c < 0 || c >= fil[r].n) return;
  idx = fil[r].itens[c];
  ci = cat_item(idx);
  if (!ci) return;
  painel = 1;
  focoRes.fileira = r;
  focoRes.coluna = c;
  focoRes.colunaLembrada[r] = c;
  itemFoco.indice = idx;
  itemFoco.rect = rectRes[r][c];
  itemFoco.arte = ci->backdrop[0] ? ci->backdrop : ci->poster;
  itemFoco.titulo = ci->titulo;
  itemFoco.genero = ci->genero;
  itemFoco.meta = ci->meta;
  temItemFoco = 1;
}

void busca_evento(const SDL_Event *e) {
  if (e->type == SDL_QUIT) { sair = 1; return; }
  SDL_Keycode k = e->key.keysym.sym;

  // OK ON THE PILL DECIDES ON RELEASE: only there is it known whether it was a tap or a long
  // press. A KEYUP without a KEYDOWN seen here is not a click (the top bar decides on
  // KEYDOWN and the KEYUP of the same tap falls on this screen — home's issue #8).
  if ((k == SDLK_RETURN || k == SDLK_KP_ENTER) && painel == 2) {
    if (e->type == SDL_KEYDOWN) {
      if (!okPress) { okPress = 1; okLongo = 0; okDesde = SDL_GetTicks(); }
    } else if (e->type == SDL_KEYUP && okPress) {
      Uint32 dur = SDL_GetTicks() - okDesde;
      okPress = 0; okDesde = 0;
      if (okLongo) okLongo = 0;
      else if (dur >= NV_HOLD_MS) recentesRemover();
      else recentesAcionar();
    }
    return;
  }
  if (e->type == SDL_KEYUP && (k == SDLK_RETURN || k == SDLK_KP_ENTER)) {
    okPress = 0; okLongo = 0; okDesde = 0;
  }
  if (e->type != SDL_KEYDOWN) return;

  if (painel == 4) {
    if (!(e->key.keysym.mod & (KMOD_CTRL | KMOD_ALT | KMOD_GUI)) &&
        ((k >= SDLK_a && k <= SDLK_z) || (k >= SDLK_0 && k <= SDLK_9)))
      painel = 0;
    else {
      if (k == SDLK_ESCAPE || k == SDLK_AC_BACK || k == SDLK_BACKSPACE)
        painel = 0;
      else if (k == SDLK_UP) {
        if (focoAtalho > 0) focoAtalho--;
        else painel = 0;
      } else if (k == SDLK_DOWN && focoAtalho + 1 < BU_ATALHOS_N) focoAtalho++;
      else if (k == SDLK_LEFT) painel = 0;
      else if (k == SDLK_RIGHT) painel = 3;
      else if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
        discover_atalho(focoAtalho);
        painel = 3;
      }
      return;
    }
  }

  if (painel == 3 && (k == SDLK_AC_BACK || k == SDLK_ESCAPE ||
                      k == SDLK_BACKSPACE)) {
    discover_evento(e);
    if (discover_quer_sair()) painel = 0;
    return;
  }

  if (k == SDLK_BACKSPACE && painel == 0) {
    if (nConsulta > 0) { consulta[--nConsulta] = 0; refiltrar(); }
    return;
  }
  if (k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE) {
    // In the results, Back returns to the keyboard: it is the inverse movement of what
    // led there. Only from the keyboard does it close the screen.
    if (painel != 0) painel = 0;
    else { registrarConsulta(); sair = 1; }
    return;
  }

  if (painel == 2) {
    // Letter from the PHYSICAL keyboard with focus on the pills: goes to the on-screen
    // keyboard and types — the owner started a new search, does not want to choose a pill.
    if (!(e->key.keysym.mod & (KMOD_CTRL | KMOD_ALT | KMOD_GUI)) &&
        ((k >= SDLK_a && k <= SDLK_z) || (k >= SDLK_0 && k <= SDLK_9))) {
      painel = 0;
    } else {
      switch (k) {
        case SDLK_TAB: painel = 0; break;
        case SDLK_LEFT:
          // The first pill of the ROW returns to the keyboard, like the first column
          // of the results. On the others, it walks to the previous one.
          if (focoRec == 0 || focoRec >= nRecLayout || focoRec - 1 >= nRecLayout ||
              recLin[focoRec - 1] != recLin[focoRec]) painel = 0;
          else focoRec--;
          break;
        case SDLK_RIGHT:
          // End of the row stops: jumping to the row below from the right
          // mismatches LEFT, which at the start of the row goes back to the keyboard.
          if (focoRec + 1 < nRecLayout && recLin[focoRec + 1] == recLin[focoRec])
            focoRec++;
          break;
        case SDLK_UP:
          if (recLin[focoRec] == 0) sair = 1;
          else recentesVertical(-1);
          break;
        case SDLK_DOWN: recentesVertical(1);  break;
        default: break;
      }
      return;
    }
  }

  if (painel == 3) {
    // Whoever starts typing on the physical keyboard returns to the search with the same touch.
    if (!(e->key.keysym.mod & (KMOD_CTRL | KMOD_ALT | KMOD_GUI)) &&
        ((k >= SDLK_a && k <= SDLK_z) || (k >= SDLK_0 && k <= SDLK_9) ||
         k == SDLK_SPACE)) { discover_ocultar(); painel = 0; }
    else {
      discover_evento(e);
      if (discover_quer_sair()) {
        if (k == SDLK_UP && recentesVisiveis()) recentesEntrar();
        else painel = 0;
      }
      return;
    }
  }

  if (painel == 0) {
    if (!(e->key.keysym.mod & (KMOD_CTRL | KMOD_ALT | KMOD_GUI)) &&
        ((k >= SDLK_a && k <= SDLK_z) || (k >= SDLK_0 && k <= SDLK_9) || k == SDLK_SPACE)) {
      if (nConsulta + 1 < BU_MAX_CONSULTA && (k != SDLK_SPACE || nConsulta)) {
        consulta[nConsulta++] = (char)k; consulta[nConsulta] = 0; refiltrar();
      }
      return;
    }
    if (k == SDLK_TAB && nFil > 0) { registrarConsulta(); painel = 1; return; }
    if (k == SDLK_TAB && recentesVisiveis()) { recentesEntrar(); return; }
    if (k == SDLK_TAB && nConsulta == 0) { painel = 3; return; }
    switch (k) {
      case SDLK_LEFT:
        // At the edge of the grid, left stays on Search. The menu is above.
        (void)focus_mover_grade(&focoKb, -1, 0);
        break;
      case SDLK_RIGHT:
        // Passing the LAST column of the keyboard enters the results. It is the only
        // bridge between the two panels, and that is why it cannot fail
        // silently: with no results at all, focus stays where it is.
        // With the field empty the bridge leads to the integrated Discover.
        if (focoKb.coluna >= KB_COLUNAS[focoKb.fileira] - 1) {
          if (nFil > 0) { registrarConsulta(); painel = 1; }
          else if (nConsulta == 0) painel = 3;
        } else focus_mover_grade(&focoKb, 1, 0);
        break;
      // GRID, and not rows: see focus_mover_grade. This is where the
      // jump to a random letter when going up or down on the keyboard came from.
      case SDLK_UP:
        if (focoKb.fileira == 0) sair = 1;
        else focus_mover_grade(&focoKb, 0, -1);
        break;
      case SDLK_DOWN:
        if (focoKb.fileira == BU_KB_FILEIRAS - 1 && nConsulta == 0) {
          painel = 4; focoAtalho = 0;
        } else focus_mover_grade(&focoKb, 0, 1);
        break;
      case SDLK_RETURN: case SDLK_KP_ENTER: aplicarTecla(); break;
      default: break;
    }
    return;
  }

  switch (k) {
    case SDLK_TAB: painel = 0; break;
    case SDLK_LEFT:
      // Going back from the first column of the results returns focus to the keyboard.
      if (focoRes.coluna == 0) painel = 0;
      else focus_mover(&focoRes, -1, 0);
      break;
    case SDLK_RIGHT:
      // In search, each tap should select the next visible title.
      focus_mover(&focoRes, 1, 0);
      break;
    case SDLK_UP:
      if (focoRes.fileira == 0) sair = 1;
      else focus_mover(&focoRes, 0, -1);
      break;
    case SDLK_DOWN: focus_mover(&focoRes, 0,  1); break;
    case SDLK_RETURN: case SDLK_KP_ENTER:
      if (focoRes.fileira < nFil && focoRes.coluna < fil[focoRes.fileira].n) {
        registrarConsulta();
        pedido = fil[focoRes.fileira].itens[focoRes.coluna];
      }
      break;
    default: break;
  }
}

void busca_atualizar(float dt, Uint32 agora) {
  if (nConsulta == 0) discover_atualizar(dt, agora);
  // THE NETWORK RESULT ARRIVES AFTER THE KEY. refiltrar() only runs when the
  // owner types, so without this the addon's response arrived, stayed stored
  // and NEVER appeared — the screen kept showing the local filter from the moment
  // the last letter was pressed. Here the count of the current term is watched
  // per frame, and a change rebuilds the list just once.
  { char alvo[BU_MAX_CONSULTA * 2];
    static int ultimoRemoto = -1, ultimaGeracao = -1;
    normalizar(consulta, alvo, sizeof alvo);
    if ((int)strlen(alvo) >= 2) {
      int n = desc_busca_n(alvo), g = desc_busca_geracao();
      if (n != ultimoRemoto || g != ultimaGeracao) {
        ultimoRemoto = n;
        refiltrar();
        ultimaGeracao = desc_busca_geracao();
      }
    } else {
      ultimoRemoto = -1;
      ultimaGeracao = -1;
    } }
  for (int f = 0; f < BU_KB_FILEIRAS; f++)
    for (int c = 0; c < KB_COLUNAS[f]; c++) {
      float alvo = (painel == 0 && focus_indice(&focoKb, f, c)) ? 1.0f : 0.0f;
      animTecla[f][c] = anim_mola(animTecla[f][c], alvo, dt,
                                  alvo > animTecla[f][c] ? NV_MOLA_FOCO : NV_MOLA_DESFOCO);
    }
  for (int r = 0; r < BU_MAX_FILEIRAS; r++)
    for (int c = 0; c < BU_MAX_POR_FIL; c++) {
      float alvo = (painel == 1 && focus_indice(&focoRes, r, c)) ? 1.0f : 0.0f;
      animRes[r][c] = anim_mola(animRes[r][c], alvo, dt,
                                alvo > animRes[r][c] ? NV_MOLA_FOCO : NV_MOLA_DESFOCO);
    }
  // Badge preload (disponivel.h): the focused row around the focus, then
  // the rows above and below, nearest first. Only while the focus rests.
  if (nFil > 0 && disp_quer_candidatos(agora, 700000 + focoRes.fileira * 64 + focoRes.coluna)) {
    for (int dr = -1; dr <= 1; dr++) {
      int r = focoRes.fileira + dr;
      if (r < 0 || r >= nFil) continue;
      for (int c = 0; c < fil[r].n && c < BU_MAX_POR_FIL; c++) {
        const CatItem *ci = cat_item(fil[r].itens[c]);
        int d = c > focoRes.coluna ? c - focoRes.coluna : focoRes.coluna - c;
        if (ci && d <= 6) disp_candidato(ci, d + (dr ? 8 : 0));
      }
    }
    disp_passo();
  }
  { int item = painel == 1 && focoRes.fileira < nFil &&
                 focoRes.coluna < fil[focoRes.fileira].n
                 ? fil[focoRes.fileira].itens[focoRes.coluna] : -1;
    // NO EXPANSION in Search (Roro, 09/12, as in See all): the results are a
    // grid to scan, and a card growing to 16:9 shoves its neighbours aside.
    if (item < 0 || !NV_BUSCA_EXPANDE || !ajustes_expandir_poster()) {
      expFileira = expColuna = expItem = -1; expDesde = 0; expAbre = 0;
    } else {
      if (expFileira != focoRes.fileira || expColuna != focoRes.coluna || expItem != item) {
        expFileira = focoRes.fileira; expColuna = focoRes.coluna;
        expItem = item; expDesde = agora; expAbre = 0;
      }
      if (agora - expDesde >= (Uint32)(ajustes_expandir_poster_atraso() * 1000.0f)) {
        const CatItem *ci = cat_item(item);
        // The wide image only starts to open once it has arrived; the poster stays in
        // place during the network request.
        if (ci && ci->backdrop[0] &&
            tex_obter_larg(ci->backdrop, NV_BUSCA_POSTER_H * 16.0f / 9.0f))
          expAbre = ajustes_animacoes_reduzidas() ? 1.0f
                    : anim_mola(expAbre, 1.0f, dt, NV_MOLA_TELA);
      }
    } }
  animCampo = anim_mola(animCampo, painel == 0 ? 1.0f : 0.0f, dt, NV_MOLA_FOCO);
  if (painel == 2 && okPress && !okLongo && agora - okDesde >= NV_HOLD_MS) {
    okLongo = 1;
    recentesRemover();
  }
  if (painel != 2) { okPress = 0; okLongo = 0; }
  for (int i = 0; i < BU_REC_ITENS; i++) {
    float alvo = (painel == 2 && i == focoRec) ? 1.0f : 0.0f;
    animRec[i] = anim_mola(animRec[i], alvo, dt,
                           alvo > animRec[i] ? NV_MOLA_FOCO : NV_MOLA_DESFOCO);
  }

  // Scrolls only what is needed for the focused row to fit entirely in the usable area —
  // scrolling proportional to the index would hide the first row before the
  // user had reached it.
  if (painel == 1 && nFil > 0) {
    float topo = focoRes.fileira * NV_BUSCA_ROW_PASSO;
    // The focused poster grows downward; reserving that height too avoids
    // cutting the name and the metadata at the end of the scrollable area.
    float base = topo + NV_BUSCA_ROW_TRILHO + NV_BUSCA_POSTER_H * 1.055f + 70.0f;
    if (topo - scrollAlvo < 0.0f)             scrollAlvo = topo;
    if (base - scrollAlvo > BU_RES_AREA_H)    scrollAlvo = base - BU_RES_AREA_H;

    // Horizontal scroll of the focused row, same rule as the home.
    int r = focoRes.fileira;
    float util = BU_DIR - BU_RES_X;
    float esq = focoRes.coluna * NV_BUSCA_CARD_PASSO;
    float dir = esq + NV_BUSCA_CARD_W;
    float alvoX = scrollX[r];
    if (r == expFileira && expAbre > 0.0f)
      dir += (NV_BUSCA_POSTER_H * 1.055f * 16.0f / 9.0f
              - NV_BUSCA_CARD_W * 1.055f) * expAbre;
    if (dir - alvoX > util) alvoX = dir - util;
    if (esq - alvoX < 0.0f) alvoX = esq;
    if (alvoX < 0.0f) alvoX = 0.0f;
    scrollX[r] = anim_mola2(&velX[r], scrollX[r], alvoX, dt, NV_MOLA2_SCROLL);
  } else {
    scrollAlvo = 0.0f;
  }
  if (scrollAlvo < 0.0f) scrollAlvo = 0.0f;
  scrollY = anim_mola2(&velY, scrollY, scrollAlvo, dt, NV_MOLA2_SCROLL);
}

// --- Drawing -----------------------------------------------------------------
// Query field: no decorative button that cannot receive focus.
static void desenhaCabecalho(Uint32 agora) {
  float x = BU_KB_X;
  float raio = 0.5f;
  GfxRect campo = { x, BU_HEAD_Y, BU_KB_W, BU_HEAD_H };
  float ar, ag, ab;
  ajustes_acento(&ar, &ag, &ab);
  gfx_cor(campo, raio, 1.0f, 1.0f, 1.0f, 0.14f + 0.06f * animCampo);
  // THE MAGNIFYING GLASS, inside the field: it is what says "this is a search" without the placeholder,
  // which vanishes as soon as the first letter goes in.
  { float ci = 0.48f + 0.16f * animCampo;
    gfx_icone((GfxRect){ campo.x + BU_CAMPO_PADX,
                         campo.y + (campo.h - 32.0f) * 0.5f, 32.0f, 32.0f },
              "menu_search", ci, ci, ci + 0.02f, 1.0f); }

  float tx = campo.x + BU_CAMPO_PADX + 32.0f + 20.0f;
  if (nConsulta) {
    TxtLinha l = txt_linha_corta(TXT_HEADLINE, consulta, 245, 246, 250, 255,
                                campo.w - 2 * BU_CAMPO_PADX - 12 - 56);
    txt_desenhar(l, tx, campo.y + (campo.h - l.h) * 0.5f);
    tx += l.w + 6.0f;
  } else {
    // Same text as the web's placeholder.
    TxtLinha l = txt_linha_corta(TXT_HEADLINE, "Buscar filmes e séries",
                                 255, 255, 255, 255, campo.w - 112.0f);
    txt_desenhar_alpha(l, tx, campo.y + (campo.h - l.h) * 0.5f, 0.40f);
  }
  // The cursor pulses in the highlight color, and not in fixed white. The glow
  // blinks only when the input is active, so it is feedback and not ornament.
  if (painel == 0 && nConsulta > 0 && (agora / 500) % 2 == 0) {
    GfxRect cur = { tx, campo.y + 18.0f, 3.0f, campo.h - 36.0f };
    gfx_cor(cur, 0.5f, ar, ag, ab, 0.95f);
  }
}

static void desenhaTeclado(void) {
  char rotulo[8];
  for (int f = 0; f < BU_KB_FILEIRAS; f++) {
    for (int c = 0; c < KB_COLUNAS[f]; c++) {
      float k = animTecla[f][c];
      GfxRect base = retanguloTecla(f, c);
      float esc = 1.0f + BU_TECLA_ESCALA * k;
      GfxRect t = { base.x - base.w * (esc - 1.0f) * 0.5f,
                    base.y - base.h * (esc - 1.0f) * 0.5f,
                    base.w * esc, base.h * esc };
      // The matrix stays uniform even when focus changes key.
      { float ar, ag, ab; ajustes_acento(&ar, &ag, &ab);
        // Letters sit straight on the glass (1.6); only the top action row
        // keeps a faint key shape.
        if (f == 0) gfx_cor(t, BU_TECLA_RAIO, 1.0f, 1.0f, 1.0f, 0.10f);
        if (k > 0.01f) {
          gfx_cor(t, BU_TECLA_RAIO, ar, ag, ab, k);
        } }
      const char *s;
      if (f > 0) {
        rotulo[0] = TECLAS[(f - 1) * BU_KB_COLS + c]; rotulo[1] = 0;
        s = rotulo;
      } else s = (c == 0) ? i18n("espaço") : (c == 1 ? i18n("apagar") : i18n("limpar"));
      // Two cached rasters (resting and focused ink) crossfaded by k. A colour
      // mixed per frame was a NEW text line every frame of the focus
      // animation: measured ~20-30 rasterizations per key while moving around
      // the keyboard, all competing for the per-frame text budget.
      int tinta = ajustes_tinta_foco();
      TxtEstilo est = (f > 0) ? TXT_TITULO3 : TXT_PG_FIM;
      TxtLinha l = txt_linha(est, s, 224, 224, 224, 255);
      float lx = t.x + (t.w - l.w) * 0.5f, ly = t.y + (t.h - l.h) * 0.5f;
      if (k < 0.99f) txt_desenhar_alpha(l, lx, ly, 1.0f - k);
      if (k > 0.01f) {
        TxtLinha lf = txt_linha(est, s, tinta, tinta, tinta, 255);
        txt_desenhar_alpha(lf, lx, ly, k);
      }
    }
  }
  if(nConsulta == 0) {
    float y=BU_KB_Y+BU_KB_FILEIRAS*BU_KB_PASSO+66.0f;   // below the glass panel
    TxtLinha titulo=txt_linha(TXT_COND_CAPTION2,"Explore por interesse",168,172,180,255);
    txt_desenhar_alpha(titulo,BU_KB_X,y,1);
    for(int i=0;i<BU_ATALHOS_N;i++) {
      float yy=y+38+i*42;
      int sel=painel==4 && focoAtalho==i;
      if(sel) {
        float ar,ag,ab; ajustes_acento(&ar,&ag,&ab);
        gfx_cor((GfxRect){BU_KB_X-12,yy+6,4,28},.5f,ar,ag,ab,1);
      }
      int c=sel?248:190;
      TxtLinha label=txt_linha(TXT_COND_PG_FIM,atalhosBusca[i],c,c,c,255);
      txt_desenhar_alpha(label,BU_KB_X,yy,1);
    }
  } else {
    float y=BU_KB_Y+BU_KB_FILEIRAS*BU_KB_PASSO+18.0f;
    const char *d1=nFil?i18n("→   Resultados"):i18n("OK   Digitar");
    TxtLinha dica=txt_linha(TXT_CAPTION2,d1,150,154,163,255);
    txt_desenhar_alpha(dica,BU_KB_X,y,.9f);
  }
}

// Web's empty state: title 56/600 and support 24/400 rgb(179,179,179). Here it
// goes on the RIGHT, in place of the rows, because the central strip is taken by
// the keyboard.
static void desenhaVazio(void) {
  int carregando = nConsulta >= 2 && desc_busca_carregando();
  const char *t1 = carregando ? "Buscando nos addons..."
                 : nConsulta >= 2 ? "Nenhum título recebido" : "O que vamos assistir?";
  const char *t2 = carregando ? "Filmes e séries aparecem assim que cada catálogo responder."
                 : nConsulta >= 2 ? "Os resultados dos addons aparecem aqui."
                 : "Digite ao menos 2 letras de um filme ou série.";
  TxtLinha l1 = txt_linha(TXT_COND_TITULO2, t1, 255, 255, 255, 255);
  TxtLinha l2 = txt_linha(TXT_COND_DET_META, t2, 179, 179, 179, 255);
  float cx = BU_RES_X + (BU_DIR - BU_RES_X) * 0.5f;
  float y = BU_RES_Y + 180.0f;
  txt_desenhar_alpha(l1, cx - l1.w * 0.5f, y, 0.96f);
  txt_desenhar_alpha(l2, cx - l2.w * 0.5f, y + l1.h + 18.0f, 0.85f);
  if (nConsulta >= 2 && !carregando) {
    TxtLinha ajuda = txt_linha(TXT_CAPTION2,
        "Se não aparecerem, confira a conexão ou tente outro nome.", 179, 183, 190, 255);
    txt_desenhar(ajuda, cx - ajuda.w * 0.5f, y + l1.h + l2.h + 42);
  }
}

// Recent searches, in place of the empty state. Term: resting surface
// 0.10/0.11/0.13 (that of the Library rows — it is the owner's content, not a
// command) and full highlight on focus, with the diffuse light of botoes.h behind and the
// ink of ajustes_tinta_foco(). "Limpar": the SECONDARY of botoes.h (outline
// only at rest), so as not to be read as one more term a meter away from it.
// The hint below says what OK and held OK do — without it the removal is
// invisible. During the press, a thin strip at the base of the pill fills up to
// NV_HOLD_MS: it is the warning "release now and it does not delete".
static void desenhaRecentes(Uint32 agora) {
  int n = buscasrec_n(), i, lin = 0;
  float x = BU_RES_X, y = BU_REC_Y, maxW = BU_DIR - BU_RES_X;
  const char *limpar = i18n("Limpar");
  TxtLinha tt = txt_linha(TXT_COND_TITULO3, i18n("Buscas recentes"), 255, 255, 255, 255);
  txt_desenhar(tt, BU_RES_X, BU_RES_Y);
  nRecLayout = 0;
  for (i = 0; i <= n && i < BU_REC_ITENS; i++) {
    float f = animRec[i];
    int tinta = f > 0.5f ? ajustes_tinta_foco() : 235;
    float w;
    TxtLinha l = { 0 };
    if (i < n) {
      l = txt_linha_corta(TXT_DET_BOTAO, buscasrec_termo(i), tinta, tinta, tinta, 255,
                          maxW - 2.0f * BU_REC_PADX);
      w = (float)l.w + 2.0f * BU_REC_PADX;
    } else {
      w = botao_largura(limpar, NULL, 0);
    }
    if (x > BU_RES_X && x + w > BU_DIR) { x = BU_RES_X; y += BU_REC_LINHA; lin++; }
    recRect[i] = (GfxRect){ x, y, w, BU_REC_H };
    recLin[i] = lin;
    nRecLayout = i + 1;
    if (i < n) {
      float ar, ag, ab;
      ajustes_acento(&ar, &ag, &ab);
      botao_luz(recRect[i], f, 1.0f);
      if (f > 0.01f) gfx_cor(recRect[i], NV_RAIO_PILL, ar, ag, ab, f);
      if (f < 0.99f) gfx_cor(recRect[i], NV_RAIO_PILL, 0.10f, 0.11f, 0.13f, 1.0f - f);
      txt_desenhar(l, x + BU_REC_PADX, y + (BU_REC_H - l.h) * 0.5f);
    } else {
      botao_pilula(recRect[i], limpar, NULL, f, 0, 0, 1.0f);
    }
    if (painel == 2 && i == focoRec && okPress && !okLongo) {
      float p = anim_clamp((agora - okDesde) / (float)NV_HOLD_MS, 0.0f, 1.0f);
      int t = ajustes_tinta_foco();
      GfxRect barra = { x + BU_REC_PADX, y + BU_REC_H - 10.0f,
                        (w - 2.0f * BU_REC_PADX) * p, 4.0f };
      if (barra.w > 1.0f) gfx_cor(barra, 0.5f, t / 255.0f, t / 255.0f, t / 255.0f, 0.9f);
    }
    x += w + BU_REC_GAP;
  }
  { TxtLinha d = txt_linha(TXT_CAPTION2, i18n("OK   Buscar de novo      Segure OK   Remover"),
                           150, 153, 162, 255);
    txt_desenhar_alpha(d, BU_RES_X, y + BU_REC_H + 32.0f, 0.9f); }
}

static void desenhaResultados(Uint32 agora) {
  // One sweep per new focus on the results grid (revela.h).
  float varreFoco = revela_varre(&revVarre, painel == 1
                                 ? focoRes.fileira * 64 + focoRes.coluna : -1, agora);
  temItemFoco = 0;
  if (nConsulta == 0) {
    if (painel == 2 && recentesVisiveis()) desenhaRecentes(agora);
    else { nRecLayout = 0; discover_desenhar(agora,painel==3); }
    return;
  }
  nRecLayout = 0;
  if (nFil == 0) { desenhaVazio(); return; }

  gfx_recorte(BU_RES_X - 8.0f, BU_RES_Y - 30.0f,
              (BU_DIR - BU_RES_X) + 16.0f, BU_RES_AREA_H + 30.0f);

  for (int r = 0; r < nFil; r++) {
    float ry = BU_RES_Y + r * NV_BUSCA_ROW_PASSO - scrollY;
    if (ry > NV_TELA_H + 100.0f || ry + NV_BUSCA_ROW_PASSO < -100.0f) continue;

    // Catalog title 48/600 and the origin 20/400 right below (margin-top 4).
    TxtLinha tt = txt_linha_corta(TXT_COND_TITULO3, fil[r].titulo, 255, 255, 255, 255,
                                  BU_DIR - BU_RES_X);
    txt_desenhar(tt, BU_RES_X, ry);
    if (fil[r].origem) {
      char org[96];
      snprintf(org, sizeof org, i18n("de %s"), fil[r].origem);
      TxtLinha ts = txt_linha_corta(TXT_COND_CAPTION2, org, 179, 179, 179, 255,
                                   BU_DIR - BU_RES_X);
      txt_desenhar_alpha(ts, BU_RES_X, ry + NV_BUSCA_ROW_SUB, 0.95f);
    }

    float cardY = ry + NV_BUSCA_ROW_TRILHO;
    // Two passes: the focused item has to stay ON TOP of the neighbors, otherwise the
    // border of the poster beside it cuts the focus ring.
    for (int passe = 0; passe < 2; passe++)
      for (int c = 0; c < fil[r].n && c < BU_MAX_POR_FIL; c++) {
        float f = animRes[r][c];
        if ((passe == 1) != (f > 0.01f)) continue;
        const CatItem *ci = cat_item(fil[r].itens[c]);
        if (!ci) continue;

        float px = BU_RES_X + c * NV_BUSCA_CARD_PASSO - scrollX[r];
        float escala = 1.0f + 0.055f * f;
        float baseW = NV_BUSCA_CARD_W * escala;
        float ph = NV_BUSCA_POSTER_H * escala;
        float abertura = r == expFileira ? expAbre : 0.0f;
        float extra = (ph * 16.0f / 9.0f - baseW) * abertura;
        if (extra < 0.0f) extra = 0.0f;
        if (r == expFileira && c > expColuna) {
          float escF = 1.0f + 0.055f * animRes[r][expColuna];
          px += (NV_BUSCA_POSTER_H * escF * 16.0f / 9.0f
                 - NV_BUSCA_CARD_W * escF) * abertura;
        }
        if (px > BU_DIR || px + NV_BUSCA_CARD_W < BU_RES_X - NV_BUSCA_CARD_W) continue;
        float abre = r == expFileira && c == expColuna ? abertura : 0.0f;
        float pw = baseW + extra * (abre > 0.0f);
        // The addon's subtitle sits right above. Anchoring the top of the poster to the
        // track lets the enlargement happen downward without covering that text.
        GfxRect poster = { px - (baseW - NV_BUSCA_CARD_W) * 0.5f,
                           cardY, pw, ph };
        float ar, ag, ab;
        // Focus is a short approach, not a jump in size: the poster
        // comes forward with the theme color and the caption follows the movement.
        //
        // THE DIVISOR IS THE HEIGHT. It was `/ NV_BUSCA_CARD_W`, and on a poster
        // (portrait) the width is the SHORTER side — but FS_SDF's `r` is measured
        // against the half-HEIGHT, so 22/248 asked for 0.089 of 372, that is 33 px
        // instead of the web's 22. Same mistake that was in home.c and detail.c.
        float raio = NV_BUSCA_RAIO / NV_BUSCA_POSTER_H;
        if (f > 0.01f) {
          GfxRect luz = { poster.x - 22.0f, poster.y - 22.0f,
                          poster.w + 44.0f, poster.h + 44.0f };
          ajustes_acento(&ar, &ag, &ab);
          gfx_rect(luz, 0, GFX_SOMBRA, 1.0f, 0, 0, 0.5f,
                   ar, ag, ab, 0.24f * f);
          // 3 px against the poster and CONCENTRIC: the ring grew 3 px on
          // each side but reused the poster's normalized radius, so its corner
          // closed ~3 px earlier than it should.
          gfx_anel_fora(poster, raio, 0.0f, 3.0f, ar, ag, ab, f);
        }

        const char *arte = abre > 0.5f && ci->backdrop[0] ? ci->backdrop
                         : ci->poster[0] ? ci->poster
                         : (ci->backdrop[0] ? ci->backdrop : NULL);
        if (arte && tex_falhou(arte)) {
          const char *alternativa = arte == ci->poster ? ci->backdrop : ci->poster;
          if (alternativa[0] && !tex_falhou(alternativa)) arte = alternativa;
        }
        if (abre > 0.01f && ci->backdrop[0] && abre <= 0.5f)
          (void)tex_obter_larg(ci->backdrop, ph * 16.0f / 9.0f);
        GLuint tex = arte ? tex_obter_larg(arte, poster.w) : 0;
        if (!tex && abre > 0.5f && ci->poster[0]) {
          arte = ci->poster;
          tex = tex_obter_larg(arte, baseW);
        }
        float aArte = revela_arte(&revRes[r][c], tex != 0, agora);
        if (tex) {
          // Without the aspect the 2:3 art stretches; and the poster is precisely where this
          // jumps out, because they all sit side by side.
          if (aArte < 0.999f)
            gfx_cor(poster, raio, NV_COR_ESQUELETO_R, NV_COR_ESQUELETO_G,
                    NV_COR_ESQUELETO_B, 1.0f);
          gfx_tex_aspect_atual = tex_aspecto(arte);
          if (painel == 1 && focoRes.fileira == r && focoRes.coluna == c)
            gfx_varre_atual = varreFoco;
          gfx_rect(poster, tex, GFX_CARD, f, 0.0f, 0.0f, raio, 0, 0, 0, aArte);
          gfx_varre_atual = 0.0f;
          gfx_tex_aspect_atual = 0.0f;
        } else {
          // VISIBLE skeleton, the same as the home's: #2C2C2C. See the note there — a
          // background-toned placeholder reads as a broken card, not as loading. With the
          // light passing while the art may still arrive.
          if (arte && !tex_falhou(arte))
            gfx_esqueleto(poster, raio, NV_COR_ESQUELETO_R, NV_COR_ESQUELETO_G,
                          NV_COR_ESQUELETO_B, 1.0f);
          else if (ajustes_estilo16())
            arte_ausente_desenhar(poster, raio, ci->titulo, 0, 1.0f);
          else
            gfx_cor(poster, raio, NV_COR_ESQUELETO_R, NV_COR_ESQUELETO_G,
                    NV_COR_ESQUELETO_B, 1.0f);
        }

        // Same labels as the Home cards (cartaorot.h).
        cartao_rotulos(ci, poster.x, poster.y, poster.w, poster.h, f, aArte * (1.0f - abre));

        if (abre > 0.5f) {
          gfx_rect(poster, 0, GFX_VEU, 0, 0, 0, raio, 0, 0, 0,
                   (abre - 0.5f) * 1.45f);
          { GLuint logo = ci->logo[0] ? tex_obter_larg(ci->logo, poster.w * 0.42f) : 0;
            float asp = logo ? tex_aspecto(ci->logo) : 0.0f;
            if (logo && asp > 0.0f) {
              float lw = poster.w * 0.42f, lh = lw / asp;
              if (lh > 80.0f) { lh = 80.0f; lw = lh * asp; }
              gfx_rect((GfxRect){poster.x + 20.0f, poster.y + poster.h - lh - 20.0f,
                                  lw, lh}, logo,
                       tex_marca_escura(ci->logo) ? GFX_MARCA : GFX_TEXTO,
                       0, 0, 0, 0, 1, 1, 1, abre);
            } else {
              TxtLinha nome = txt_linha_corta(TXT_COND_CALLOUT, ci->titulo,
                                              255, 255, 255, 255, poster.w - 40.0f);
              txt_desenhar_alpha(nome, poster.x + 20.0f,
                                 poster.y + poster.h - nome.h - 22.0f, abre);
            } }
        }

        // Name 28/500 white at 8 from the poster; year 20/400 rgb(179) at 4 from the name.
        TxtLinha tn = txt_linha_corta(TXT_COND_CALLOUT, ci->titulo, 255, 255, 255, 255,
                                      baseW);
        float ny = poster.y + poster.h + NV_BUSCA_NOME_GAP;
        txt_desenhar_alpha(tn, poster.x, ny,
                           anim_mistura(0.82f, 1.0f, f) * (1.0f - abre));
        if (ci->meta[0]) {
          TxtLinha td = txt_linha_corta(TXT_COND_CAPTION2, ci->meta, 179, 179, 179, 255,
                                        baseW);
          txt_desenhar_alpha(td, poster.x, ny + tn.h + NV_BUSCA_DATA_GAP,
                             0.92f * (1.0f - abre));
        }

        if (painel == 1 && focus_indice(&focoRes, r, c)) {
          itemFoco.indice = fil[r].itens[c];
          itemFoco.rect   = poster;
          itemFoco.arte   = ci->backdrop[0] ? ci->backdrop : ci->poster;
          itemFoco.titulo = ci->titulo;
          itemFoco.genero = ci->genero;
          itemFoco.meta   = ci->meta;
          temItemFoco = 1;
        }
        rectRes[r][c] = poster;
        // The expanded card can go beyond the results' clip. The cursor's
        // target covers only the part the person really sees.
        { float x0 = poster.x > BU_RES_X ? poster.x : BU_RES_X;
          float y0 = poster.y > BU_RES_Y - 30.0f ? poster.y : BU_RES_Y - 30.0f;
          float x1 = poster.x + poster.w < BU_DIR ? poster.x + poster.w : BU_DIR;
          float limiteY = BU_RES_Y + BU_RES_AREA_H;
          float y1 = poster.y + poster.h < limiteY ? poster.y + poster.h : limiteY;
          ponteiro_alvo(x0, y0, x1 - x0, y1 - y0,
                        ponteiroResultadoFocar, NULL, r, c); }
      }
  }
  gfx_sem_recorte();
}

void busca_desenhar(Uint32 agora) {
  // Background #0d0d0d, measured in the web's .search-screen-shell — darker than the
  // home's gray, and the web uses the same tone on both.
  GfxRect tela = { 0, 0, NV_TELA_W, NV_TELA_H };
  // The screen was already cleared with THIS SAME COLOR by glClearColor/glClear in
  // main.c before app_desenhar. Painting over it was a full-screen layer
  // thrown away per frame — and the dominant cost on this GPU is fill
  // rate (gfx.c records that TWO full-screen layers dropped the
  // Mali-G71 to ~40fps). Do not put back without first changing the clear color.
  (void)tela;
  // 1.6 look: blurred home art behind everything, and the field plus the
  // keyboard inside one frosted glass panel.
  ajustes_fundo_desfocado();
  { GfxRect vidro = { BU_KB_X - 22.0f, BU_HEAD_Y - 22.0f, BU_KB_W + 44.0f,
                      BU_KB_Y + BU_KB_FILEIRAS * BU_KB_PASSO + 64.0f - (BU_HEAD_Y - 22.0f) };
    gfx_cor(vidro, 30.0f / vidro.w, 0.78f, 0.80f, 0.84f, 0.18f);
    gfx_rect(vidro, 0, GFX_ANEL, 0, 0.0025f, 0, 30.0f / vidro.w, 1.0f, 1.0f, 1.0f, 0.20f); }
  desenhaCabecalho(agora);
  desenhaTeclado();
  desenhaResultados(agora);
}
