#include "catalogo.h"
#include "tendencia.h"
#include "artereserva.h"
// WEAK: the light tests compile catalogo.c alone (tests/catcache.sh and
// five siblings) and do not want any order history. In the whole app
// tendencia.c defines the real one and wins over this.
__attribute__((weak)) void tend_registrar(const CatFileira *f, const CatItem *itens) { (void)f; (void)itens; }
__attribute__((weak)) int arte_reserva_registrar(const char *url, const char *imdb, int poster) { (void)url; (void)imdb; (void)poster; return 1; }
#include "idioma.h"
#include "descoberta.h"
#include "progresso.h"
// The disk cache depends on these three: dados.h says WHERE it can write,
// sessao.h and perfis.h say WHOSE it is and what is written. See the long note
// about caminhoCache further below.
#include "dados.h"
#include "sessao.h"
#include "perfis.h"
#include <pthread.h>
#include <stdio.h>

static int mesmoTitulo(const char *a, const char *b);
static int aplicarProgressoDoDisco(void);

// --- WHO CAN SWAP THE VECTOR -------------------------------------------------
// Two publishers can meet: the discovery thread (cat_definir_tudo)
// and the thread that rebuilds only the "Continuar assistindo" row (cat_trocar_continuar,
// see desc_refazer_continuar). The lock is only BETWEEN publishers — the drawing
// never takes it and keeps reading by the write-order protocol: `n` is zeroed
// before the pointer is swapped, and the old block is not freed right away.
static pthread_mutex_t pubTrava = PTHREAD_MUTEX_INITIALIZER;
#include <string.h>
#include <stdlib.h>

// --- WHEN THE OLD BLOCK CAN DIE ----------------------------------------------
// The swapped-out block used to die on the NEXT swap. That protected the reader from ONE
// swap, and the drawing needs more: it takes `cat_item(i)->backdrop` at the
// start of the frame and only hands it to tex_obter_* later, and a frame on the C9
// takes over 100 ms. Two swaps in that interval — the startup per-row
// publishing, the assembly publishing along with the "Continuar assistindo" thread, or
// a cat_acrescentar* from another thread — and the block was freed from under it.
//
// Worse: there were THREE garbage lists (lixoTroca, lixoLote, lixoAcr), each freed by the
// next swap OF ITS KIND, and the "one swap" guard did not always hold.
//
// The symptom in the field (1.3.3, 1.4.1, 1.4.3, always right after the home
// reassembled with the addons' catalogs):
//   [tex] decode falhou (Couldn't open ���̑C) tam=-1 magica=00000000: ���̑C
// `backdrop` is the FIRST field of CatItem, so the backdrop of item 0 — the
// highlight, the first "Continuar assistindo" card — is the first byte of the
// block, where the allocator writes its pointers after the free. The texture
// cache copied those bytes as a path. tests/catvida.sh reproduces it with ASan.
//
// Now the block goes to a single list and is only freed by cat_quadro(), on the
// drawing thread, when the frame in which it was swapped has already ENDED. The most
// recent one is always kept, so that whoever reads outside the drawing keeps the
// slack of a swap they already had. The ceiling exists so memory does not grow if
// the drawing stops turning frames; hitting it is a sign something is very wrong.
#define CAT_APOSENTADOS_MAX 16
static CatItem *aposentados[CAT_APOSENTADOS_MAX];
static int nAposentados;

// Sob pubTrava.
static void aposentar(CatItem *bloco) {
  if (!bloco) return;
  if (nAposentados == CAT_APOSENTADOS_MAX) {
    static int avisou;
    if (!avisou) {
      avisou = 1;
      printf("[cat] %d blocos trocados sem virada de quadro; liberando o mais velho\n",
             CAT_APOSENTADOS_MAX);
      fflush(stdout);
    }
    free(aposentados[0]);
    memmove(aposentados, aposentados + 1,
            sizeof aposentados[0] * (size_t)(CAT_APOSENTADOS_MAX - 1));
    nAposentados--;
  }
  aposentados[nAposentados++] = bloco;
}

// Runs at the start of the frame, so everything in the list was swapped during a
// frame that has already finished. Only the most recent remains (the slack of one swap).
void cat_quadro(void) {
  int k;
  pthread_mutex_lock(&pubTrava);
  if (nAposentados > 1) {
    for (k = 0; k < nAposentados - 1; k++) free(aposentados[k]);
    aposentados[0] = aposentados[nAposentados - 1];
    nAposentados = 1;
  }
  pthread_mutex_unlock(&pubTrava);
}

int cat_blocos_aposentados(void) {
  int q;
  pthread_mutex_lock(&pubTrava);
  q = nAposentados;
  pthread_mutex_unlock(&pubTrava);
  return q;
}

// Allocated as it arrives, not sized by a guessed number.
static CatItem *itens;
static CatFileira fils[CAT_FIL_MAX];
static int nFils;
static int nAlocado;
// 1 while the catalog on screen came from the disk cache, and not from this
// session's network. See the note in catalogo.h.
static int veioDoCache;

// Ensures room for `quero` items. Returns 0 if it was not possible (and the caller continues
// with what it already had, which is better than losing everything).
static void garantirFaixas(int quantos);
static void zerarFaixas(int quantos);

static int garantirEspaco(int quero) {
  CatItem *novo;
  int alvo;
  if (quero <= nAlocado) return 1;
  if (quero > CAT_MAX) quero = CAT_MAX;
  alvo = nAlocado ? nAlocado * 2 : 64;
  while (alvo < quero) alvo *= 2;
  novo = realloc(itens, sizeof(CatItem) * (size_t)alvo);
  if (!novo) return 0;
  memset(novo + nAlocado, 0, sizeof(CatItem) * (size_t)(alvo - nAlocado));
  itens = novo;
  nAlocado = alvo;
  return 1;
}
static char dirGravacao[512];

// Episodes of all titles in a single vector, with a range per title. A
// [title][episode] matrix would spend memory for the worst case across 40 titles
// of which most are movies and have no episodes at all.
// 1200 and not 600: a long series (soap opera, anime) overflowed the vector and the
// response to the overflow was to ZERO the episode range of ALL titles —
// opening a big series erased the episodes of the other screens visited.
// It is ~200 B per CatEp: doubling costs ~120 KB, half the problem solved.
#define CAT_EP_MAX 1200
static CatEp eps[CAT_EP_MAX];
// Episode ranges per title, the same size as the item vector — which
// now grows, so these do too.
static int  *epIni, *epQtd, nEps;
// GOES UP ON EVERY SWAP OF THE WHOLE CATALOG. Whoever stores an index (the detail
// page does) needs to know it stopped being valid — and, in the case of the
// episodes, that its range was ZEROED along with it and nobody will re-request it by themselves.
static unsigned catRevisao;
// GOES UP ON EVERY CHANGE TO AN ITEM, and not just on the block swap: list mark
// (naLista), progress, item appended or replaced. It exists so that whoever
// shows a LIST DERIVED from the catalog (the Saved panel) can ask
// "did anything change?" in O(1) per frame, instead of comparing the count and the
// first item — the snapshot the panel used did not see a mark change and,
// when it fired, the rebuild walked the whole catalog (2000 items
// of 15 KB each, a cache miss per item on the TV's ARM). Atomic: discovery
// writes from another thread. See cat_revisao_itens in catalogo.h.
static unsigned catMudancas;
static void mudou(void) { __atomic_add_fetch(&catMudancas, 1u, __ATOMIC_RELEASE); }

// Playback progress is a position, not proof that the title was
// marked as watched. Trakt's history is kept separately, by stable
// identity, so that a catalog swap does not turn index into identity
// and so that high progress does not mask a known real history.
typedef struct {
  char imdb[32];
  char tipo[8];
  int conhecido;
  int visto;
} CatHistorico;

static CatHistorico historico[CAT_MAX];
static int nHistorico;

static void id_base(const char *origem, char *destino, size_t tam) {
  if (!destino || tam == 0) return;
  prog_content_id(destino, (unsigned)tam, origem, NULL, NULL);
}

static const char *tipo_base(const char *tipo) {
  if (tipo && (!strcmp(tipo, "series") || !strcmp(tipo, "show"))) return "series";
  return "movie";
}

static int historico_pos(const char *imdb, const char *tipo, int criar) {
  char id[32];
  int i;
  id_base(imdb, id, sizeof id);
  if (!id[0]) return -1;
  for (i = 0; i < nHistorico; i++)
    if (!strcmp(historico[i].imdb, id) &&
        !strcmp(historico[i].tipo, tipo_base(tipo))) return i;
  if (!criar || nHistorico >= CAT_MAX) return -1;
  snprintf(historico[nHistorico].imdb, sizeof historico[nHistorico].imdb, "%s", id);
  snprintf(historico[nHistorico].tipo, sizeof historico[nHistorico].tipo, "%s", tipo_base(tipo));
  return nHistorico++;
}

// Internal read for the modal: -1 = history not yet queried, 0 = confirmed
// not watched, 1 = confirmed watched.
int cat_historico_estado_id(const char *imdb, const char *tipo);
int cat_historico_estado_item(int indice) {
  const CatItem *it = cat_item(indice);
  if (!it || !it->imdb[0]) return -1;
  return cat_historico_estado_id(it->imdb, it->tipo);
}

// THE SAME READ BY ID, for whoever has no index: the menu opened from the Saved
// panel talks about a title that may not be in the catalog (it came only from the local
// list, see salvospainel.c). The table is already by IMDb + type; the index above
// only served to reach those two fields.
int cat_historico_estado_id(const char *imdb, const char *tipo) {
  int p;
  if (!imdb || !imdb[0]) return -1;
  p = historico_pos(imdb, tipo ? tipo : "movie", 0);
  return p >= 0 && historico[p].conhecido ? historico[p].visto : -1;
}

// Updates the history snapshot only after a 2xx response from
// Trakt. The key is the IMDb without an episode suffix, never the vector index.
void cat_historico_definir_id(const char *imdb, const char *tipo, int visto) {
  int p = historico_pos(imdb, tipo, 1);
  if (p < 0) return;
  historico[p].conhecido = 1;
  historico[p].visto = visto ? 1 : 0;
}

// Compatibility for old callers that only know the IMDb. The series is
// inferred from the catalog itself when possible; the episode suffix is the
// fallback for items that have not yet entered the vector.
const char *cat_tipo_por_imdb(const char *imdb) {
  int i = cat_indice_por_imdb(imdb);
  if (i >= 0 && cat_item(i)) return cat_item(i)->tipo;
  return (imdb && strchr(imdb, ':')) ? "series" : "movie";
}

// How many ranges already exist. Without this number it is not possible to zero ONLY the new tail,
// and it was because it did not exist that the function below zeroed everything.
static int nFaixas;

// GROWING THE VECTOR MUST NOT ERASE THE EPISODES OF WHOEVER WAS ALREADY IN IT.
//
// This function did a memset on the WHOLE vector, and it is called by cat_acrescentar and
// by the batch append — two paths that only ADD at the end and do NOT touch anyone's
// index. The effect, measured on the C9: the detail page of "Os
// Aspones" published the 7 episodes at 13.8 s (`[desc] ... 7 episodios
// publicados`, `[t] episodios na tela`), the next title that discovery
// appended zeroed everyone's epQtd, and the episodes section vanished from the
// page — with the D-pad jumping from "Temporadas" straight to the tabs, because a
// section with zero columns is impassable (focus.c). The owner saw a series page
// with nowhere to see the episodes.
//
// Whoever NEEDS to invalidate everything is cat_definir_tudo, where the indices really
// change — and there the call is explicit, right below `nEps = 0`.
static void garantirFaixas(int quantos) {
  int *a, *b;
  if (quantos < 1) return;
  a = realloc(epIni, sizeof(int) * (size_t)quantos);
  b = realloc(epQtd, sizeof(int) * (size_t)quantos);
  if (a) epIni = a;
  if (b) epQtd = b;
  // realloc does NOT initialize what grew: the new tail comes out with garbage, and a
  // garbage epQtd makes cat_episodio read outside the episode vector.
  if (quantos > nFaixas) {
    size_t novos = (size_t)(quantos - nFaixas);
    if (epIni) memset(epIni + nFaixas, 0, sizeof(int) * novos);
    if (epQtd) memset(epQtd + nFaixas, 0, sizeof(int) * novos);
  }
  nFaixas = quantos;
}

// Catalog swap: the indices changed and no old range is valid.
static void zerarFaixas(int quantos) {
  nFaixas = 0;
  garantirFaixas(quantos);
}
static int n = 0;

// Copies the field up to the next '|' (or end of line), without overflowing the destination.
static const char *campo(const char *p, char *destino, size_t tam) {
  size_t k = 0;
  while (*p && *p != '|' && *p != '\n') {
    if (k + 1 < tam) destino[k++] = *p;
    p++;
  }
  destino[k] = 0;
  return (*p == '|') ? p + 1 : p;
}

int cat_carregar(const char *dirArte) {
  char caminho[600];
  snprintf(caminho, sizeof caminho, "%s/catalogo.txt", dirArte);
  FILE *f = fopen(caminho, "r");
  if (!f) { printf("catalogo: %s ausente, seguindo sem ele\n", caminho); return 0; }

  char linha[2048];
  n = 0;
  while (n < CAT_MAX && garantirEspaco(n + 1) && fgets(linha, sizeof linha, f)) {
    if (linha[0] == '\n' || linha[0] == '#') continue;
    CatItem *it = &itens[n];
    char rel[512];
    const char *p = linha;
    p = campo(p, rel, sizeof rel);
    // the paths in the file are relative to the art folder
    if (rel[0]) snprintf(it->backdrop, sizeof it->backdrop, "%s/%s", dirArte, rel);
    else it->backdrop[0] = 0;
    snprintf(it->backdropCatalogo, sizeof it->backdropCatalogo, "%s", it->backdrop);
    p = campo(p, rel, sizeof rel);
    if (rel[0]) snprintf(it->poster, sizeof it->poster, "%s/%s", dirArte, rel);
    else it->poster[0] = 0;
    p = campo(p, rel, sizeof rel);
    if (rel[0]) snprintf(it->logo, sizeof it->logo, "%s/%s", dirArte, rel);
    else it->logo[0] = 0;
    p = campo(p, it->titulo, sizeof it->titulo);
    p = campo(p, it->genero, sizeof it->genero);
    // The package catalog stores the genre ALREADY COMPOSED and in English
    // ("Filme  ·  Science Fiction  ·  Action"). Translates each piece between the
    // separators; the first ("Filme"/"Programa de TV") already comes in Portuguese and
    // goes through the table unchanged. Done here, on read, because `genero` is
    // read by several screens and translating in the drawing would leave each one to resolve
    // it on its own.
    { char saida[sizeof it->genero]; size_t o = 0;
      const char *q = it->genero;
      const char *SEP = "  \xc2\xb7  ";
      while (*q && o + 1 < sizeof saida) {
        const char *sp = strstr(q, SEP);
        char parte[64]; size_t n = sp ? (size_t)(sp - q) : strlen(q);
        const char *pt;
        if (n >= sizeof parte) n = sizeof parte - 1;
        memcpy(parte, q, n); parte[n] = 0;
        // THE FIRST PIECE IS NOT A GENRE, and that is why it cannot go through
        // desc_genero_pt. It is the type label, and the package already stores it in
        // PORTUGUESE ("Filme  ·  Science Fiction"): desc_genero_pt only knows
        // English->Portuguese and, with English on, returns everything intact. The
        // result was "Programa de TV  ·  Action  ·  Adventure" in an
        // all-English interface — right genres, only the type in
        // Portuguese. Reported on an OLED48A2PUA and reproduced here.
        // i18n() is the one that has the keys Filme->Movie and Programa de TV->TV Show.
        pt = o ? desc_genero_pt(parte) : i18n(parte);
        o += (size_t)snprintf(saida + o, sizeof saida - o, "%s%s",
                              o ? SEP : "", pt);
        if (!sp) break;
        q = sp + strlen(SEP);
      }
      if (o) snprintf(it->genero, sizeof it->genero, "%s", saida); }
    p = campo(p, it->meta, sizeof it->meta);
    p = campo(p, it->classificacao, sizeof it->classificacao);
    campo(p, it->sinopse, sizeof it->sinopse);
    it->imdb[0] = 0;
    snprintf(it->tipo, sizeof it->tipo, "movie");
    n++;
  }
  fclose(f);

  // ids.txt is a SEPARATE file, one line "tt1234567<TAB>movie|series" per
  // title, in the same order. It stayed out of catalogo.txt so as not to touch the order
  // of the columns of a file that already has a parser and data. Without it the app runs
  // the same, it just cannot ask the addons for sources.
  snprintf(caminho, sizeof caminho, "%s/ids.txt", dirArte);
  f = fopen(caminho, "r");
  if (f) {
    int i = 0;
    while (i < n && fgets(linha, sizeof linha, f)) {
      char *tab = strchr(linha, '\t');
      char *fim;
      if (tab) {
        *tab = 0;
        snprintf(itens[i].tipo, sizeof itens[i].tipo, "%s", tab + 1);
        fim = itens[i].tipo + strlen(itens[i].tipo);
        while (fim > itens[i].tipo && (fim[-1] == '\n' || fim[-1] == '\r')) *--fim = 0;
      }
      snprintf(itens[i].imdb, sizeof itens[i].imdb, "%s", linha);
      { char *e = itens[i].imdb + strlen(itens[i].imdb);
        while (e > itens[i].imdb && (e[-1] == '\n' || e[-1] == '\r')) *--e = 0; }
      i++;
    }
    fclose(f);
    printf("catalogo: %d ids\n", i);
  }

  // Cast comes in a separate file, one line per title, in the same order:
  // "name~role~photo;name~role~photo|direction". Separate because its size is very
  // different from the rest and it would change the catalog line with every extra actor.
  snprintf(caminho, sizeof caminho, "%s/elenco.txt", dirArte);
  FILE *fe = fopen(caminho, "r");
  if (fe) {
    for (int i = 0; i < n && fgets(linha, sizeof linha, fe); i++) {
      char *barra = strchr(linha, '|');
      if (barra) {
        *barra = 0;
        char *d = barra + 1, *fim = d + strlen(d);
        while (fim > d && (fim[-1] == '\n' || fim[-1] == '\r')) *--fim = 0;
        snprintf(itens[i].direcao, sizeof itens[i].direcao, "%s", d);
      }
      char *p2 = linha;
      while (*p2 && itens[i].nElenco < CAT_ELENCO_MAX) {
        char *pv = strchr(p2, ';');
        if (pv) *pv = 0;
        char *t1 = strchr(p2, '~');
        if (t1) {
          *t1 = 0;
          char *t2 = strchr(t1 + 1, '~');
          if (t2) *t2 = 0;
          int k = itens[i].nElenco;
          snprintf(itens[i].elenco[k].nome, 64, "%s", p2);
          snprintf(itens[i].elenco[k].papel, 64, "%s", t1 + 1);
          if (t2 && t2[1] && t2[1] != '\n')
            snprintf(itens[i].elenco[k].foto, 512, "%s/%s", dirArte, t2 + 1);
          itens[i].nElenco++;
        }
        if (!pv) break;
        p2 = pv + 1;
      }
    }
    fclose(fe);
  }

  // extra.txt: "nota|logoProv|nomeProv|progresso|temporada|episodio|restanteMin", in the
  // same order. Progress came in as the FOURTH column so as not to invalidate old
  // files: when missing, the field stays 0 and the bar vanishes, which is the
  // right behavior for whoever never started the title.
  snprintf(caminho, sizeof caminho, "%s/extra.txt", dirArte);
  FILE *fx = fopen(caminho, "r");
  if (fx) {
    for (int i = 0; i < n && fgets(linha, sizeof linha, fx); i++) {
      char c1[32] = "", c2[512] = "", c3[64] = "", c4[16] = "";
      char c5[16] = "", c6[16] = "", c7[16] = "";
      const char *q = linha;
      q = campo(q, c1, sizeof c1);
      q = campo(q, c2, sizeof c2);
      q = campo(q, c3, sizeof c3);
      q = campo(q, c4, sizeof c4);
      q = campo(q, c5, sizeof c5);
      q = campo(q, c6, sizeof c6);
      campo(q, c7, sizeof c7);
      itens[i].nota = atoi(c1);
      // PROGRESS AND REMAINING MINUTES DO NOT GO IN, and the columns stay so as not to
      // invalidate the file of whoever still generates it.
      //
      // extra.txt is a snapshot of the library of WHOEVER PACKAGED IT, and the fourth column is
      // how much HE watched of each title. In a distributed package this becomes a
      // progress bar on a movie the person never opened — and, together with the home's
      // reserve row, a full "Continuar assistindo" of a stranger's titles
      // on the first startup. It is issue #19, and the same class as the
      // art/collections.json that left the .ipk: the packager's data displayed as
      // if it were the user's.
      //
      // The real progress arrives right below, from progresso.c, and later from the
      // account and Trakt via sync. Season and episode stay: they are metadata of the
      // title (which episode the package describes), not anyone's consumption.
      (void)c4; (void)c7;
      itens[i].temporada = atoi(c5);
      itens[i].episodio  = atoi(c6);
      if (c2[0]) snprintf(itens[i].provLogo, sizeof itens[i].provLogo, "%s/%s", dirArte, c2);
      snprintf(itens[i].provNome, sizeof itens[i].provNome, "%s", c3);
    }
    fclose(fx);
  }

  // Progress recorded IN THIS app (progresso.c). Comes after extra.txt on
  // purpose — what was watched here is more recent than the snapshot brought from the
  // web app.
  { int aplicados = aplicarProgressoDoDisco();
    if (aplicados) printf("catalogo: %d progressos deste app\n", aplicados); }

  // episodios.txt: "indice|temporada|episodio|nome|duracao|data|sinopse".
  // Index first because only some titles have episodes — one line per
  // title, as in the other files, would waste most of the lines.
  snprintf(caminho, sizeof caminho, "%s/episodios.txt", dirArte);
  { FILE *fe2 = fopen(caminho, "r");
    nEps = 0;
    zerarFaixas(nAlocado);   // carga do zero: nenhuma faixa antiga vale
    if (fe2) {
      while (nEps < CAT_EP_MAX && fgets(linha, sizeof linha, fe2)) {
        char c1[8], c2[8], c3[8];
        const char *q = linha;
        int alvo;
        CatEp *ep = &eps[nEps];
        memset(ep, 0, sizeof *ep);
        q = campo(q, c1, sizeof c1);
        alvo = atoi(c1);
        if (alvo < 0 || alvo >= n) continue;
        q = campo(q, c2, sizeof c2);
        q = campo(q, c3, sizeof c3);
        ep->temporada = atoi(c2);
        ep->episodio  = atoi(c3);
        q = campo(q, ep->nome, sizeof ep->nome);
        q = campo(q, ep->duracao, sizeof ep->duracao);
        q = campo(q, ep->data, sizeof ep->data);
        q = campo(q, ep->sinopse, sizeof ep->sinopse);
        { char rel[512] = "";
          campo(q, rel, sizeof rel);
          if (rel[0]) snprintf(ep->thumb, sizeof ep->thumb, "%s/%s", dirArte, rel); }
        if (!epQtd[alvo]) epIni[alvo] = nEps;
        epQtd[alvo]++;
        nEps++;
      }
      fclose(fe2);
      printf("catalogo: %d episodios\n", nEps);
    }
  }

  int comElenco = 0;
  for (int i = 0; i < n; i++) if (itens[i].nElenco) comElenco++;
  printf("catalogo: %d titulos, %d com elenco (item0: %d atores, dir='%s')\n",
         n, comElenco, n ? itens[0].nElenco : 0, n ? itens[0].direcao : "");
  return n;
}

// --- DISK CACHE --------------------------------------------------------------
//
// See the note in catalogo.h. The header carries the version AND the sizeof(CatItem):
// the sizeof is what really protects, because adding a field to the struct
// changes the layout without anyone remembering to bump the version by hand.
// ONLY THE PROTOTYPE, and not #include "ajustes.h": that header pulls in
// <SDL2/SDL.h>, and catalogo.c is compiled without SDL by tests/catcache.sh — which is
// precisely this cache's test. Including the header swaps a light test for
// one that needs the whole graphics library to check an fwrite.
int ajustes_idioma_ingles(void);

#define CACHE_MAGIA  0x4E56434Bu   /* "NVCK" */
// VERSION 2: the header started to carry the owner's identity. Bumping the version
// is not a formality — a version 1 file read with this struct would give a
// garbage user and a garbage profile, and the comparison below would refuse it
// by chance instead of by rule.
// VERSION 3: the header started to carry the LANGUAGE. `CatItem.genero` stores the
// type label ALREADY TRANSLATED ("Programa de TV · Drama"), assembled at parse time
// — and the cache writes the whole CatItem. Without this field, a home
// saved in Portuguese kept saying "Programa de TV" and "Filme" after
// the person switched to English, forever, while the rest of the screen (which goes
// through i18n on every draw) was already translated. Reported on an OLED48A2PUA.
// VERSION 4: CatItem.elenco grew from 6 to CAT_ELENCO_MAX (12) in issue #94.
// The header already writes sizeof(CatItem) and would refuse the file by size — the
// version goes up anyway so the reason for the refusal is the new field, and not a
// "different size" that nobody remembers the origin of.
// VERSION 6: the Trakt link became PER PROFILE (traktauth.c). Up to 5 the
// profile 2 without its own Trakt used profile 1's, and the cache written with
// profile 2 stores 1's Trakt watchlist, "continuar" and lists with the
// header saying "profile 2" — the identity matches and 2's home would open
// with 1's Trakt until the network replaced it. The format did NOT change: a file from 5
// with profile 1 is still correct (it was the owner of that Trakt) and is accepted, so
// profile 1 does not pay for a startup without cache for nothing; that of any other
// profile is refused and deleted.
#define CACHE_VERSAO 6
#define CACHE_VERSAO_SO_P1 5

typedef struct {
  unsigned magia, versao, tamItem, tamFileira;
  int nItens, nFileiras;
  // WHOSE CACHE THIS IS. See the cat_apagar_cache note in catalogo.h: without
  // these two fields, the first opening after switching account or
  // profile showed the PREVIOUS one's home — watchlist, continue watching and the
  // friends feed with name and avatar — until the network replaced it. And it is not just
  // cosmetic: each CatFileira carries `base[600]`, a field of that size because
  // Xperience embeds a JWT in the PATH (see catalogo.h). The file carries
  // the previous user's addon credential.
  char usuario[64];   // JWT `sub`; "" when logged out
  int  perfil;        // perfis_ativo()
  int  ingles;        // ajustes_idioma_ingles() when the file was written
} CacheCab;

// Who is logged in NOW. Called at both ends — write and read — and that is why the
// file is only accepted by whoever wrote it.
//
// `sub` and not the token: the access_token ROTATES on renewal, and keying by it
// would make the same person lose the cache every time the session renewed.
static void identidadeAtual(char *usr, size_t tam, int *perfil) {
  const char *u = sessao_usuario();
  snprintf(usr, tam, "%s", u ? u : "");
  *perfil = perfis_ativo();
}

// Last folder where the cache was looked up or written. It exists only for
// cat_apagar_cache, which is called from logout and has no `dirArte` in hand.
//
// No lock, on purpose: dados_dir() does not change after dados_iniciar,
// so the discovery thread always rewrites here the SAME bytes the main
// thread already wrote at startup. A lock would protect a write that changes
// nothing — and the only case where the value differs, an empty dados_dir(), is the
// device where nothing is writable and so there is no cache in contention.
static char dirCache[512];

// THE WRITABLE FOLDER WINS OVER `dirArte`, AND THE CHOICE LIVES HERE AND NOT IN THE
// CALLERS.
//
// `dirArte` is the PACKAGE. On the Tizen target it is /app/art, which comes from
// --preload-file (tools/tizen.sh) and is therefore MEMFS: RAM, erased on every
// reload. Writing there DOES NOT FAIL — fopen returns a FILE*, fwrite writes, rename
// works, and none of it survives closing the app. The measured effect is that
// on Tizen this cache never existed in practice: every opening redid the ~30
// requests and waited the 14.5 s that the note in catalogo.h records.
//
// The app already solved this once for the ART cache — src/main.c points
// tex_cache_dir at dados_dir()/cache for the same reason and with the same note.
//
// Here the rule stays INSIDE the module, and not in the callers, because the reader
// (home.c) and the writer (descoberta.c) are different files: fixing only
// one, the two would start to disagree about where the file is, which is worse than the
// defect. This way the two ends change together by construction.
//
// STARTUP ORDER, which is what makes this work: dados_iniciar runs in
// main.c BEFORE app_iniciar, and app_iniciar is what calls home_iniciar and
// therefore cat_ler_cache. dados_dir() is already valid at read time.
//
// `dados_dir()` can be "" when no candidate accepted writes (see
// src/dados.h) — in that case it goes back to the usual behavior.
static void caminhoCache(const char *dirArte, char *dst, size_t tam) {
  const char *d = dados_dir();
  if (!d || !*d) d = (dirArte && *dirArte) ? dirArte
                                           : (dirCache[0] ? dirCache : ".");
  if (d != dirCache) snprintf(dirCache, sizeof dirCache, "%s", d);
  snprintf(dst, tam, "%s/catalogo-rede.bin", d);
}

// WRITING BINARY OUTSIDE dados_gravar, ON PURPOSE AND WITH THE ACCOUNTING DONE.
//
// dados_gravar measures the content with strlen (see src/dados.h) and so stops at the
// first zero — useless for a struct dump. But it is not just an fwrite:
// it also takes the filesystem lock and marks the flush. Whoever writes
// outside owes both, and both matter precisely on the target
// this file is moving to:
//
//   LOCK — cat_gravar_cache runs on the DISCOVERY THREAD. In WASM the filesystem
//   is a JavaScript structure shared between workers and is NOT
//   safe across threads; the symptom measured in dados.c of ignoring this was the whole app
//   FREEZING, with no error at all, with the sync thread writing while the
//   main loop flushed. Dumping 1.7 MB of catalog is that scenario.
//
//   FLUSH — in Emscripten fclose only touches the IDBFS in RAM. Whoever takes the
//   file to IndexedDB is dados_sincronizar(), on the main loop, and it only does
//   anything when someone marked dirty. Without dados_marcar_sujo here, switching folder
//   would solve nothing: the cache would keep dying on close, only in a
//   different folder.
//
// These three public functions of dados.h had NO caller until now
// (tex_cache.c writes without them); the equivalent internal locks already run inside
// dados_gravar and dados_sincronizar, so the mechanism is alive — what was
// missing was someone from outside using it.
//
// HEAVY DIRTY (0) and not light (1), unlike the image cache: this
// file is written ONCE per session, when the full catalog arrives
// (~14.5 s after opening), and not every frame. The light one's delay is 15 s —
// enough for the owner to close the app right after the home settles and lose
// exactly what this cache exists to keep. One extra flush per
// session is the price, and it still rides along with the next sync write.
//
// Outside Emscripten the three are no-ops inside dados.c; keeping them out of the
// native build avoids dragging dados.c into tests that only want the catalog.
#ifdef __EMSCRIPTEN__
#define CACHE_FS_TRAVAR()   dados_fs_travar()
#define CACHE_FS_LIBERAR()  dados_fs_liberar()
#define CACHE_MARCAR_SUJO() dados_marcar_sujo(0)
#else
#define CACHE_FS_TRAVAR()   ((void)0)
#define CACHE_FS_LIBERAR()  ((void)0)
#define CACHE_MARCAR_SUJO() ((void)0)
#endif

int cat_apagar_cache(void) {
  char caminho[600];
  int foi;
  caminhoCache(NULL, caminho, sizeof caminho);
  CACHE_FS_TRAVAR();
  foi = (remove(caminho) == 0);
  CACHE_FS_LIBERAR();
  // THE REMOVAL ALSO NEEDS TO BE FLUSHED. On Tizen deleting only from the IDBFS in
  // RAM leaves the file intact in IndexedDB, and it comes back whole on the next
  // opening — a logout that deleted nothing, with the appearance of having deleted.
  if (foi) {
    CACHE_MARCAR_SUJO();
    printf("[cat] cache do catalogo apagado\n");
    fflush(stdout);
  }
  return foi;
}

// Called by discovery when the COMPLETE catalog from the network replaces the cache's.
// From here on the screen is already this session's.
void cat_cache_substituido(void) { veioDoCache = 0; }

int cat_gravar_cache_se_identidade(const char *dirArte, const char *donoEsperado,
                                   int perfilEsperado) {
  char caminho[600], tmp[620];
  CacheCab c;
  FILE *f;
  if (n < 1 && nFils < 1) return 0;
  caminhoCache(dirArte, caminho, sizeof caminho);
  // Writes to a temporary and renames: whoever reads on the next opening never gets a
  // half-written file if the app is closed in the middle of the write.
  snprintf(tmp, sizeof tmp, "%s.tmp", caminho);
  // Zero the WHOLE header before filling: `usuario` has 64 bytes and
  // `sub` uses 36. Without this the rest would be stack garbage, and the file would stop
  // being identical for the same state — which makes any byte-by-byte check
  // impossible and leaks a piece of stack to disk.
  memset(&c, 0, sizeof c);
  c.magia = CACHE_MAGIA; c.versao = CACHE_VERSAO;
  c.ingles = ajustes_idioma_ingles();
  c.tamItem = (unsigned)sizeof(CatItem);
  c.tamFileira = (unsigned)sizeof(CatFileira);
  c.nItens = n; c.nFileiras = nFils;
  identidadeAtual(c.usuario, sizeof c.usuario, &c.perfil);
  if (!donoEsperado || strcmp(c.usuario, donoEsperado) || c.perfil != perfilEsperado)
    return 0;
  CACHE_FS_TRAVAR();
  f = fopen(tmp, "wb");
  if (!f) { CACHE_FS_LIBERAR(); return 0; }
  if (fwrite(&c, sizeof c, 1, f) != 1 ||
      fwrite(itens, sizeof(CatItem), (size_t)n, f) != (size_t)n ||
      (nFils > 0 &&
       fwrite(fils, sizeof(CatFileira), (size_t)nFils, f) != (size_t)nFils)) {
    fclose(f); remove(tmp); CACHE_FS_LIBERAR(); return 0;
  }
  fclose(f);
  // A profile/account switch during serialization must not publish the old
  // catalogue under the new private identity.
  { char donoAgora[sizeof c.usuario]; int perfilAgora;
    identidadeAtual(donoAgora, sizeof donoAgora, &perfilAgora);
    if (strcmp(donoAgora, donoEsperado) || perfilAgora != perfilEsperado) {
      remove(tmp); CACHE_FS_LIBERAR(); return 0;
    }
  }
  if (rename(tmp, caminho) != 0) { remove(tmp); CACHE_FS_LIBERAR(); return 0; }
  CACHE_FS_LIBERAR();
  CACHE_MARCAR_SUJO();
  printf("[cat] cache gravado em %s: %d titulos, %d fileiras\n",
         caminho, n, nFils);
  fflush(stdout);
  return 1;
}

int cat_gravar_cache(const char *dirArte) {
  char dono[64]; int perfil;
  identidadeAtual(dono, sizeof dono, &perfil);
  return cat_gravar_cache_se_identidade(dirArte, dono, perfil);
}

int cat_ler_cache(const char *dirArte) {
  char caminho[600];
  char usuario[64];
  int perfil = 0;
  CacheCab c;
  FILE *f;
  CatItem *novo;
  CatFileira lidas[CAT_FIL_MAX];
  int nLidas = 0;
  caminhoCache(dirArte, caminho, sizeof caminho);
  f = fopen(caminho, "rb");
  if (!f) return 0;
  if (fread(&c, sizeof c, 1, f) != 1) { fclose(f); return 0; }
  // REFUSE instead of reading it crooked. Different struct = file from another build.
  if (c.magia != CACHE_MAGIA ||
      !(c.versao == CACHE_VERSAO ||
        (c.versao == CACHE_VERSAO_SO_P1 && c.perfil == 1)) ||
      c.tamItem != sizeof(CatItem) || c.tamFileira != sizeof(CatFileira) ||
      c.nItens < 0 || c.nItens > CAT_MAX ||
      c.nFileiras < 0 || c.nFileiras > CAT_FIL_MAX) {
    fclose(f);
    printf("[cat] cache descartado (formato de outra build)\n");
    remove(caminho);
    return 0;
  }
  // ANOTHER PERSON'S CACHE IS REFUSED AND DELETED, not just ignored.
  //
  // Ignoring would leave the file on disk, and it carries the previous account's catalogs
  // with the `base` of each row — which on Xperience carries a JWT
  // inside the path itself. A cache left over is a credential left over.
  //
  // Deleting here is the safety net, not the front door: logout should
  // call cat_apagar_cache (see catalogo.h). This check also covers the
  // case that logout does not see — switching PROFILE within the same account, which does not
  // go through sync_esquecer_usuario.
  c.usuario[sizeof c.usuario - 1] = 0;
  identidadeAtual(usuario, sizeof usuario, &perfil);
  // THE LANGUAGE GOES INTO THE SAME COMPARISON, and for the same reason as the other two:
  // the file carries text already assembled for a language. Bumping the version invalidates
  // old files ONCE; without this line, switching language after that would not
  // invalidate anything and the home would go back to saying "Programa de TV" in English.
  if (strcmp(c.usuario, usuario) != 0 || c.perfil != perfil ||
      c.ingles != ajustes_idioma_ingles()) {
    fclose(f);
    printf("[cat] cache descartado (era de outro usuario/perfil/idioma)\n");
    fflush(stdout);
    CACHE_FS_TRAVAR();
    remove(caminho);
    CACHE_FS_LIBERAR();
    CACHE_MARCAR_SUJO();
    return 0;
  }
  novo = malloc(sizeof(CatItem) * (size_t)(c.nItens > 0 ? c.nItens : 1));
  if (!novo) { fclose(f); return 0; }
  if (fread(novo, sizeof(CatItem), (size_t)c.nItens, f) != (size_t)c.nItens) {
    free(novo); fclose(f); remove(caminho); return 0;
  }
  if (c.nFileiras > 0) {
    if (fread(lidas, sizeof(CatFileira), (size_t)c.nFileiras, f)
        != (size_t)c.nFileiras) {
      free(novo); fclose(f); remove(caminho); return 0;
    }
    nLidas = c.nFileiras;
  }
  fclose(f);
  // Reuses the block-swap path, which is already the safe one for the drawing
  // thread — and is what cuts the row windows to the real size.
  cat_definir_tudo(novo, c.nItens, lidas, nLidas);
  veioDoCache = 1;
  free(novo);
  printf("[cat] cache lido: %d titulos, %d fileiras\n", c.nItens, nLidas);
  fflush(stdout);
  return 1;
}

int cat_do_cache(void) { return veioDoCache; }

// SIGNATURE OF A CATALOG: what the home DRAWS of it — rows (key,
// title, window) and the identity of each item (imdb, type). FNV-1a over that.
// Art, synopsis and counts do not go in: they change without the home changing shape.
// It serves so that discovery knows whether what it just assembled is the SAME as what is already
// on screen, and in that case does not publish — publishing the same is reassembling the home
// for nothing, which is the owner's "it keeps reloading".
unsigned long cat_assinatura_de(const CatItem *lista, int qtd,
                                const CatFileira *fl, int nf) {
  unsigned long h = 2166136261UL;
  int i;
  const char *p;
#define MIX(str) for (p = (str); p && *p; p++) { h ^= (unsigned char)*p; h *= 16777619UL; }
  for (i = 0; i < nf; i++) {
    MIX(fl[i].chave); MIX(fl[i].titulo); MIX(fl[i].tipo);
    // The effective URL is part of the visual contract: switching the origin keeping the
    // same id must force the new row to reach the Home.
    MIX(fl[i].base); MIX(fl[i].catId);
    h ^= (unsigned long)fl[i].ini * 31UL + (unsigned long)fl[i].n; h *= 16777619UL;
    h ^= (unsigned long)fl[i].estado; h *= 16777619UL;
  }
  for (i = 0; i < qtd; i++) {
    MIX(lista[i].imdb); MIX(lista[i].tipo); MIX(lista[i].titulo);
    MIX(lista[i].poster); MIX(lista[i].backdrop); MIX(lista[i].logo);
    MIX(lista[i].backdropCatalogo); MIX(lista[i].backdropTmdb);
    MIX(lista[i].backdropTrakt); MIX(lista[i].genero); MIX(lista[i].meta);
    MIX(lista[i].classificacao); MIX(lista[i].sinopse);
  }
#undef MIX
  return h;
}

unsigned long cat_assinatura(void) {
  unsigned long h;
  pthread_mutex_lock(&pubTrava);
  h = cat_assinatura_de(itens, n, fils, nFils);
  pthread_mutex_unlock(&pubTrava);
  return h;
}

int cat_n(void) { return __atomic_load_n(&n, __ATOMIC_ACQUIRE); }

// POINTER AND COUNT OF THE SAME SWAP. The swap publishes `n = 0`, the pointer and the new
// `n`, in that order — but the TV's ARM does not guarantee that another thread sees the
// writes in the order made without a barrier, and reading the new (larger) `n` with the old
// pointer indexes beyond the end of the old block. With release/acquire, re-reading the
// pointer after the count and finding the same proves the two are from the same
// block; if it changed in the middle, it reads again.
const CatItem *cat_item(int i) {
  for (;;) {
    CatItem *p = __atomic_load_n(&itens, __ATOMIC_ACQUIRE);
    int k = __atomic_load_n(&n, __ATOMIC_ACQUIRE);
    if (!p || k <= 0) return NULL;
    if (__atomic_load_n(&itens, __ATOMIC_ACQUIRE) == p)
      return &p[((i % k) + k) % k];
  }
}

// ":<digits>:<digits>" and nothing else — the season/episode suffix.
static int ehSufixoEp(const char *r) {
  int n = 0;
  if (*r != ':') return 0;
  r++;
  while (*r >= '0' && *r <= '9') { r++; n++; }
  if (!n || *r != ':') return 0;
  r++; n = 0;
  while (*r >= '0' && *r <= '9') { r++; n++; }
  return n && !*r;
}

// IT USED TO BE "compare only up to the first ':'", because a series with progress is stored
// as "tt123:2:1" and whoever searches has only "tt123". The blind cut cost dearly on
// ids that are NOT IMDb's: a channel is "cs:channel:<hash>", and the first ':' falls right
// after the two-letter prefix — every channel became "cs", any one
// "found" the first in the list, and clicking one opened another (#37, report after
// 1.0.42: "jumps to a different channel"). The same held for "kitsu:12345".
//
// The rule now does not guess by prefix: either the two ids are equal, or what
// remains on one side is EXACTLY ":<season>:<episode>". It is the only suffix that
// this code itself creates.
static int mesmoTitulo(const char *a, const char *b) {
  size_t na, nb;
  if (!strcmp(a, b)) return 1;
  // What can remain on one side is ONLY ":<season>:<episode>", which is how
  // series progress is keyed. Whoever searches has the title's id; whoever is
  // stored may have the episode attached. Any other difference is another
  // title.
  na = strlen(a); nb = strlen(b);
  { const char *lon = na > nb ? a : b, *cur = na > nb ? b : a;
    size_t nc = na > nb ? nb : na;
    const char *r = lon + nc;
    if (strncmp(lon, cur, nc)) return 0;
    return ehSufixoEp(r); }
}

void cat_dir_gravacao(const char *dir) {
  if (dir && *dir) snprintf(dirGravacao, sizeof dirGravacao, "%s", dir);
}

int cat_indice_por_imdb(const char *imdb) {
  int i;
  if (!imdb || !imdb[0]) return -1;
  for (i = 0; i < cat_n(); i++) {
    const CatItem *c = cat_item(i);
    if (c && c->imdb[0] && mesmoTitulo(c->imdb, imdb)) return i;
  }
  return -1;
}

static int normalizarIndice(int indice) {
  int i = cat_n();
  if (i < 1) return -1;
  return ((indice % i) + i) % i;
}

void cat_apontar_episodio(int indice, int temporada, int episodio) {
  int e;
  indice = normalizarIndice(indice);
  if (indice < 0 || !(temporada > 0 && episodio > 0)) return;
  if (itens[indice].temporada != temporada || itens[indice].episodio != episodio)
    itens[indice].nomeEpisodio[0] = 0;
  itens[indice].temporada = temporada;
  itens[indice].episodio  = episodio;
  mudou();
  for (e = 0; e < cat_n_episodios(indice); e++) {
    const CatEp *ep = cat_episodio(indice, e);
    if (ep && ep->temporada == temporada && ep->episodio == episodio) {
      snprintf(itens[indice].nomeEpisodio, sizeof itens[indice].nomeEpisodio, "%s", ep->nome);
      break;
    }
  }
}

void cat_aplicar_progresso(int indice, double posSeg, double durSeg, int temporada, int episodio) {
  indice = normalizarIndice(indice);
  if (indice < 0) return;
  if (durSeg <= 1.0) {
    if (!(temporada > 0 && episodio > 0 && posSeg >= 60.0 &&
          posSeg < 4.0 * 3600.0)) return;
    itens[indice].progresso = 1;  // iniciado; porcentagem ainda desconhecida
    itens[indice].restanteMin = 0;
  } else {
    itens[indice].progresso = (int)(100.0 * posSeg / durSeg);
    itens[indice].restanteMin = (int)((durSeg - posSeg) / 60.0 + 0.5);
  }
  cat_apontar_episodio(indice, temporada, episodio);
  mudou();
}

// Reapplies what is in progresso.c onto itens[]. The records come from newest to
// oldest, and each title gets only the first one that matches: in a series with
// several recorded episodes, it is the most recent episode that the row
// and the "Retomar" want to show.
static int aplicarProgressoDoDisco(void) {
  static ProgRegistro regs[PROG_MAX];
  char *tocado;
  int k, i, m = cat_n(), aplicados = 0;
  if (m < 1) return 0;
  k = prog_ler(regs, PROG_MAX);
  if (k < 1) return 0;
  tocado = calloc((size_t)m, 1);
  if (!tocado) return 0;
  for (i = 0; i < k; i++) {
    int j;
    for (j = 0; j < m; j++) {
      int card, arco;
      if (tocado[j] || !itens[j].imdb[0]) continue;
      card = mesmoTitulo(itens[j].imdb, regs[i].contentId);
      arco = itens[j].imdbFonte[0] && itens[j].temporadaFonte > 0 &&
             itens[j].temporadaFonte == regs[i].temporada &&
             mesmoTitulo(itens[j].imdbFonte, regs[i].contentId);
      if (!card && !arco) continue;
      // THE ITEM THAT IS ALREADY NEWER THAN THE DISK DOES NOT GO BACK IN TIME. Trakt's
      // item (paused or "up next", issue #66) carries the instant in
      // retomadoMs; an older local record — S1E1 at 3% from 8/9 when
      // Trakt says "watched the whole S1E1 on 19/9, up next S1E2" — put the
      // already-watched episode back on the card, with the other one's seal. Same rule
      // as montarContinuar: the instant decides.
      if (itens[j].retomadoMs > 0 && itens[j].retomadoMs > regs[i].lastWatchedMs) { tocado[j] = 1; continue; }
      cat_aplicar_progresso(j, regs[i].posSeg, regs[i].durSeg, regs[i].temporada, regs[i].episodio);
      tocado[j] = 1;
      aplicados++;
      // The same season can have a card for the main series and another for the
      // arc. Both need to show the episode; the other arcs do not.
    }
  }
  free(tocado);
  return aplicados;
}

// TAKES THE ITEM OUT OF THE WINDOW OF THE ROW THAT CONTAINS IT. Issue #22.
//
// cat_zerar_progresso, right below, erases what the caption draws — but the card
// STAYS in the row, now without a bar, until the next catalog reassembly.
// That is what the reporter described after the fix of the three sources: "it is
// really removed, but it only disappears when I close the app and open it again".
//
// HOW, without breaking the other rows: the windows are disjoint and contiguous
// (see CatFileira in catalogo.h), so an item belongs to ONE row only.
// Shrinking `n` and shifting the rest INSIDE the window does not move any other
// row's index — what remains is an orphan slot at the end, which no row
// references. Compacting the item vector, which would be the obvious reflex, would do the
// opposite: it would change the `ini` of all the following rows.
//
// ORDER OF THE TWO WRITES, and it matters because the drawing thread reads without a lock:
// `n` goes down FIRST. A reader in the middle of this sees the row one unit smaller
// with the old content still there — a frame with a repeated card at worst —,
// never an index outside the window. In the reverse order it would read the orphan slot.
//
// THE REVISION GOES UP HERE TOO (measured on 22/09, tests/cwremover.sh). The home
// (sincronizarFileiras) gained in 1.4 a short guard by counters: with
// cat_revisao, fil_revisao, col_revisao and the number of equal rows it leaves
// without looking at the windows. This function shrank `n` without bumping anything, so the home
// kept the OLD count: the removed card was covered by its neighbor and the
// last one appeared twice (the orphan slot), and only the next republication
// fixed the row. Only when the row emptied — nFils changed — did the home
// see it right away. It is the same contract as cat_trocar_continuar, which does the same
// operation by block swap and has always bumped.
//
// THE EPISODE RANGES MOVE ALONG with the items: epIni/epQtd are per index,
// and shifting only the items left each title after the removed one with the neighbor's episodes
// on the detail page.
//
// Call with pubTrava held. `r` is the row that contains `indice`.
static void tirarDaJanela(int r, int indice) {
  CatFileira *f = &fils[r];
  int quantos, orfao;
  f->n--;
  quantos = f->ini + f->n - indice;
  orfao = f->ini + f->n;
  if (quantos > 0) {
    memmove(&itens[indice], &itens[indice + 1], sizeof(CatItem) * (size_t)quantos);
    if (epIni && epQtd && orfao < nFaixas) {
      memmove(&epIni[indice], &epIni[indice + 1], sizeof(int) * (size_t)quantos);
      memmove(&epQtd[indice], &epQtd[indice + 1], sizeof(int) * (size_t)quantos);
    }
  }
  if (epQtd && orfao < nFaixas) epQtd[orfao] = 0;
  // A row that emptied leaves the list, otherwise the home draws a title with
  // nothing underneath. Same protocol: zero the count before touching the vector.
  if (f->n < 1) {
    int k, total = nFils;
    nFils = 0;
    for (k = r; k + 1 < total; k++) fils[k] = fils[k + 1];
    nFils = total - 1;
  }
  catRevisao++; mudou();
}

// Returns 1 if it found and removed.
int cat_tirar_item_da_fileira(int indice) {
  int r;
  if (indice < 0 || indice >= n) return 0;
  pthread_mutex_lock(&pubTrava);
  for (r = 0; r < nFils; r++) {
    CatFileira *f = &fils[r];
    char nome[sizeof f->chave];
    if (indice < f->ini || indice >= f->ini + f->n) continue;
    // COPY THE NAME FIRST, because the compaction in tirarDaJanela overwrites
    // fils[r] with the next row — reading f->chave after it prints the WRONG
    // name. The test caught it: removing the three items of "retomada", the third
    // line said "populares".
    snprintf(nome, sizeof nome, "%s", f->chave);
    tirarDaJanela(r, indice);
    printf("[cat] item %d tirado da fileira \"%s\"\n", indice, nome);
    fflush(stdout);
    pthread_mutex_unlock(&pubTrava);
    return 1;
  }
  pthread_mutex_unlock(&pubTrava);
  return 0;
}

// WEAK for the same reason as tend_registrar at the top: the light tests compile
// catalogo.c without progresso.c. In the app progresso.c defines the real one.
__attribute__((weak)) int prog_removido_vence(const char *imdb, long long instanteMs) {
  (void)imdb; (void)instanteMs; return 0;
}

static int fileiraContinuar(void) {
  int r;
  for (r = 0; r < nFils; r++) if (!strcmp(fils[r].chave, "continue_watching")) return r;
  return -1;
}

// Removes from the "Continuar assistindo" window the items for which `quer`
// answers 1. From the end to the beginning, so the next index does not move under
// the loop. pubTrava held. Returns how many left.
static int podarContinuar(int (*quer)(const CatItem *, const void *), const void *u) {
  int r = fileiraContinuar(), i, tirados = 0;
  if (r < 0) return 0;
  for (i = fils[r].ini + fils[r].n - 1; r >= 0 && i >= fils[r].ini; i--) {
    if (!quer(&itens[i], u)) continue;
    { int era = nFils;
      tirarDaJanela(r, i);
      tirados++;
      if (nFils != era) break; }   // emptied: the row no longer exists
  }
  return tirados;
}

static int mesmaObraQue(const CatItem *c, const void *u) {
  char a[32], b[32];
  id_base(c->imdb, a, sizeof a);
  id_base((const char *)u, b, sizeof b);
  return a[0] && !strcmp(a, b);
}

// The removal beats the item: see prog_removido_vence. retomadoMs is Trakt/Simkl's
// paused_at or the account's lastWatched; 0 loses, and the function itself consults the
// local record for the case "watched again here".
static int removidoVence(const CatItem *c, const void *u) {
  (void)u;
  return c->imdb[0] && prog_removido_vence(c->imdb, c->retomadoMs);
}

// "REMOVE FROM CONTINUAR ASSISTINDO", RIGHT AWAY AND BY IDENTITY.
//
// By imdb, and not by the index the modal stored: the
// desc_refazer_continuar thread swaps the block (cat_trocar_continuar) at any
// instant, and an index from before the swap would remove ANOTHER title. Under pubTrava the
// search and the removal see the same block. Removes ALL the cards of the same work
// in the window — different episodes of the same series are a single card for whoever
// is looking.
int cat_tirar_continuar(const char *imdb) {
  int k;
  if (!imdb || !imdb[0]) return 0;
  pthread_mutex_lock(&pubTrava);
  k = podarContinuar(mesmaObraQue, imdb);
  pthread_mutex_unlock(&pubTrava);
  printf("[cat] %s tirado de Continuar assistindo: %d card(s)\n", imdb, k);
  fflush(stdout);
  return k;
}

void cat_zerar_progresso(int indice) {
  if (indice < 0 || indice >= n) return;
  // The four fields the home reads to decide whether the card goes into "Continuar
  // assistindo" and what to write in its caption. Zeroing only `progresso` would leave
  // the line "T1, E8 · 16 min" drawn over a card without a bar.
  itens[indice].progresso   = 0;
  itens[indice].restanteMin = 0;
  itens[indice].temporada   = 0;
  itens[indice].episodio    = 0;
  mudou();
}

void cat_salvar_progresso(int indice, double posSeg, double durSeg) {
  cat_salvar_progresso_ep(indice,posSeg,durSeg,0,0);
}

void cat_salvar_progresso_ep(int indice, double posSeg, double durSeg, int temporada, int episodio) {
  indice = normalizarIndice(indice);
  if (indice < 0 || !itens[indice].imdb[0]) return;
  // The file belongs to progresso.c: key equal to the web's, pending, with time. The
  // item's imdb may come composed ("tt123:4:9", Trakt items) — the function
  // cuts it and uses the explicit episode when there is one.
  if (!prog_gravar_local(cat_id_fonte(&itens[indice]), temporada, episodio, posSeg, durSeg)) return;
  cat_aplicar_progresso(indice, posSeg, durSeg, temporada, episodio);
}

unsigned cat_revisao(void) { return catRevisao; }
unsigned cat_revisao_itens(void) { return __atomic_load_n(&catMudancas, __ATOMIC_ACQUIRE); }

int cat_n_episodios(int indiceItem) {
  int m = cat_n();
  // epQtd is only born in garantirFaixas, which in cat_carregar comes AFTER
  // applying the progress from disk — and applying series progress asks for
  // the episodes. Without this guard the startup crashed with recorded progress.
  if (m < 1 || !epQtd) return 0;
  indiceItem = ((indiceItem % m) + m) % m;
  return epQtd[indiceItem];
}

const CatEp *cat_episodio(int indiceItem, int i) {
  int m = cat_n();
  if (m < 1 || !epQtd || !epIni) return NULL;
  indiceItem = ((indiceItem % m) + m) % m;
  if (i < 0 || i >= epQtd[indiceItem]) return NULL;
  return &eps[epIni[indiceItem] + i];
}

int cat_n_fileiras(void) { return nFils; }
const CatFileira *cat_fileira(int r) {
  return (r >= 0 && r < nFils) ? &fils[r] : NULL;
}

int cat_copiar_fileira(const char *chave, CatItem *saida, int max,
                       CatFileira *meta) {
  int r, qtd;
  if (!chave || !*chave || !saida || max < 1) return 0;
  pthread_mutex_lock(&pubTrava);
  for (r = 0; r < nFils; r++) {
    CatFileira *f = &fils[r];
    if (strcmp(f->chave, chave) || f->n < 1) continue;
    qtd = f->n < max ? f->n : max;
    if (f->ini < 0 || f->ini + qtd > n || !itens) break;
    memcpy(saida, itens + f->ini, sizeof(CatItem) * (size_t)qtd);
    if (meta) *meta = *f;
    pthread_mutex_unlock(&pubTrava);
    return qtd;
  }
  pthread_mutex_unlock(&pubTrava);
  return 0;
}

// APPENDS ONE title to the end of the catalog and returns its index.
//
// It exists for the title that came from OUTSIDE: a credit in an actor's filmography
// or an item from "Mais como este" that the owner's catalog does not have. Without this
// the item stayed greyed out and did not open, which made the filmography decorative.
//
// It uses the SAME block swap as cat_definir_tudo, for the same reason (reader
// on the drawing thread inside the old block), with two differences:
//   - it appends at the END, so the rows' (ini,n) windows remain
//     valid and do not need to be dropped;
//   - `n` is NOT zeroed: raising the count after the new block is already
//     published and safe, and zeroing would make the home blink with every title opened.
void cat_definir_na_lista(int i, int naLista) {
  if (!itens || n <= 0 || i < 0 || i >= n) return;
  // ONLY RAISES THE REVISION IF IT REALLY CHANGED: the reconcilers (salvos.c,
  // contalib.c) re-mark what was already marked, and a revision that goes up without
  // a change would make the Saved panel rebuild for nothing.
  if (itens[i].naLista == (naLista ? 1 : 0)) return;
  itens[i].naLista = naLista ? 1 : 0;
  mudou();
}

// THE SAME TITLE LIVES IN SEVERAL ROWS, each with its own copy of CatItem
// (the Trakt watchlist, "Trending", a collection). Marking only the copy of the
// held card left the others saying the opposite: saving through Trending did not
// light up the watchlist's, and removing through Trending left the watchlist's copy
// marked — the next menu went back to offering "Remover" for something already removed.
int cat_definir_na_lista_imdb(const char *imdb, int naLista) {
  int i, k = 0;
  if (!itens || n <= 0 || !imdb || !imdb[0]) return 0;
  for (i = 0; i < n; i++)
    if (!strcmp(itens[i].imdb, imdb)) {
      if (itens[i].naLista != (naLista ? 1 : 0)) { itens[i].naLista = naLista ? 1 : 0; mudou(); }
      k++;
    }
  return k;
}
int cat_imdb_na_lista(const char *imdb) {
  int i;
  if (!itens || n <= 0 || !imdb || !imdb[0]) return 0;
  for (i = 0; i < n; i++) if (itens[i].naLista && !strcmp(itens[i].imdb, imdb)) return 1;
  return 0;
}

// Updates an item mirror only when the index still belongs to the block
// currently published. The modal may receive the worker's response after
// discovery swapped the catalog; in that case ignoring is safe, writing through
// an old index could change another title.
void cat_atualizar_item(int i, const CatItem *item) {
  if (!item || !itens || n <= 0 || i < 0 || i >= n) return;
  itens[i] = *item;
  mudou();
}

// Appends N AT ONCE. cat_acrescentar copies the whole catalog on every
// call, and search called it PER RESULT: with 300 titles in the collection that is
// ~2.3 MB per copy, times 40 results, on the DRAWING thread, on every key. It was
// the freeze that showed up as "the search stutters when I type".
//
// A single block swap, following the same order as cat_definir: zero `n` before
// swapping the pointer (the drawing sees an empty catalog for one frame instead of reading
// freed memory) and do not free the old block here — a reader may be
// inside it; it dies in cat_quadro, after the current frame.
int cat_acrescentar_lote(const CatItem *v, int qtd, int *saidaIdx) {
  CatItem *novo;
  int novoN, k;
  if (!v || qtd < 1 || n < 1) return 0;
  if (n + qtd > CAT_MAX) qtd = CAT_MAX - n;
  if (qtd < 1) return 0;
  novoN = n + qtd;
  novo = malloc(sizeof(CatItem) * (size_t)novoN);
  if (!novo) return 0;
  pthread_mutex_lock(&pubTrava);
  memcpy(novo, itens, sizeof(CatItem) * (size_t)n);
  memcpy(&novo[n], v, sizeof(CatItem) * (size_t)qtd);
  { int k; for (k = 0; k < qtd; k++) {
      if (v[k].poster[0])   arte_reserva_registrar(v[k].poster,   v[k].imdb, 1);
      if (v[k].backdrop[0]) arte_reserva_registrar(v[k].backdrop, v[k].imdb, 0); } }
  if (saidaIdx) for (k = 0; k < qtd; k++) saidaIdx[k] = n + k;
  aposentar(itens);
  __atomic_store_n(&itens, novo, __ATOMIC_RELEASE);
  nAlocado = novoN;
  __atomic_store_n(&n, novoN, __ATOMIC_RELEASE);
  garantirFaixas(nAlocado);
  mudou();
  pthread_mutex_unlock(&pubTrava);
  return qtd;
}

// See catalogo.h. Same block swap as cat_acrescentar_lote (appends at the
// END, windows remain valid, `n` is not zeroed), done entirely under pubTrava:
// the caller is the discovery thread, and the "Continuar assistindo" one may be
// swapping the block at the same time.
int cat_mesclar_listas(const CatItem *v, int qtd) {
  CatItem *novo;
  int m, k, i, marcados = 0, novos = 0;
  if (!v || qtd < 1) return 0;
  pthread_mutex_lock(&pubTrava);
  // NOTHING CHANGES, NOTHING IS COPIED. It is the common case of the silent return (the same
  // list from five minutes ago): each block swap copies the whole catalog,
  // and the CatItem is over 15 KB.
  { int falta = 0;
    for (k = 0; k < qtd && !falta; k++) {
      int achou = 0;
      if (!v[k].imdb[0]) continue;
      for (i = 0; i < n && !achou; i++)
        if (!strcmp(itens[i].imdb, v[k].imdb) &&
            (!v[k].naLista || itens[i].naLista) &&
            (!v[k].naColecao || itens[i].naColecao)) achou = 1;
      if (!achou) falta = 1;
    }
    if (!falta) { pthread_mutex_unlock(&pubTrava); return 0; } }
  novo = malloc(sizeof(CatItem) * (size_t)(n + qtd > 0 ? n + qtd : 1));
  if (!novo) { pthread_mutex_unlock(&pubTrava); return 0; }
  if (n > 0) memcpy(novo, itens, sizeof(CatItem) * (size_t)n);
  m = n;
  for (k = 0; k < qtd; k++) {
    int achou = 0;
    if (!v[k].imdb[0]) continue;
    for (i = 0; i < m; i++) {
      if (strcmp(novo[i].imdb, v[k].imdb)) continue;
      if (v[k].naLista)   novo[i].naLista = 1;
      if (v[k].naColecao) novo[i].naColecao = 1;
      achou = 1;
    }
    if (achou) { marcados++; continue; }
    if (m >= CAT_MAX) continue;
    novo[m] = v[k];
    if (v[k].poster[0])   arte_reserva_registrar(v[k].poster,   v[k].imdb, 1);
    if (v[k].backdrop[0]) arte_reserva_registrar(v[k].backdrop, v[k].imdb, 0);
    m++; novos++;
  }
  aposentar(itens);
  __atomic_store_n(&itens, novo, __ATOMIC_RELEASE);
  nAlocado = m;
  __atomic_store_n(&n, m, __ATOMIC_RELEASE);
  garantirFaixas(nAlocado);
  mudou();
  pthread_mutex_unlock(&pubTrava);
  printf("[cat] listas do Trakt na tela: %d marcado(s), %d novo(s)\n", marcados, novos);
  fflush(stdout);
  return novos;
}

int cat_acrescentar(const CatItem *item) {
  CatItem *novo;
  int novoN;
  if (!item || n < 1) return -1;
  if (n >= CAT_MAX) return -1;
  novoN = n + 1;
  novo = malloc(sizeof(CatItem) * (size_t)novoN);
  if (!novo) return -1;
  pthread_mutex_lock(&pubTrava);
  memcpy(novo, itens, sizeof(CatItem) * (size_t)n);
  memcpy(&novo[n], item, sizeof(CatItem));
  aposentar(itens);
  __atomic_store_n(&itens, novo, __ATOMIC_RELEASE);
  nAlocado = novoN;
  __atomic_store_n(&n, novoN, __ATOMIC_RELEASE);
  garantirFaixas(nAlocado);
  mudou();
  if (novo[novoN - 1].poster[0]) arte_reserva_registrar(novo[novoN - 1].poster, novo[novoN - 1].imdb, 1);
  if (novo[novoN - 1].backdrop[0]) arte_reserva_registrar(novo[novoN - 1].backdrop, novo[novoN - 1].imdb, 0);
  pthread_mutex_unlock(&pubTrava);
  return novoN - 1;
}

void cat_definir(const CatItem *lista, int qtd) {
  cat_definir_tudo(lista, qtd, NULL, 0);
}

void cat_republicar_fileiras(const CatFileira *novasFils, int nNovas) {
  int k, q, v = 0;
  if (!novasFils || nNovas < 1 || n < 1) return;
  q = nNovas > CAT_FIL_MAX ? CAT_FIL_MAX : nNovas;
  pthread_mutex_lock(&pubTrava);
  // THE WINDOW THAT IS PUBLISHED BEATS THE ASSEMBLY'S, for the same key. The caller
  // (desc_remontar_fileiras) republishes the snapshot of the last complete assembly,
  // and it does not know what changed afterwards WITHOUT NETWORK: a card removed from
  // "Continuar assistindo" (cat_tirar_continuar) or a row redo
  // (cat_trocar_continuar, which slides the `ini` of the following ones). Without this the
  // next sync that reassembles the rows gave n=3 back to a window that was already
  // n=2 — the card "came back" as the first item of the row below.
  { static CatFileira ajust[CAT_FIL_MAX];
    int r;
    for (k = 0; k < q; k++) {
      ajust[k] = novasFils[k];
      for (r = 0; r < nFils; r++)
        if (!strcmp(fils[r].chave, ajust[k].chave)) {
          ajust[k].ini = fils[r].ini; ajust[k].n = fils[r].n; break;
        }
      // A key that left the published list because it EMPTIED (the last card of
      // "Continuar assistindo" removed) does not come back with the old window.
      if (r == nFils && !strcmp(ajust[k].chave, "continue_watching")) ajust[k].n = 0;
    }
    // And the one that was BORN after the assembly (cat_trocar_continuar creates the row
    // when the first title goes into progress) does not vanish: it goes in front,
    // where montar() and cat_trocar_continuar put it.
    { int cw = fileiraContinuar(), tem = 0;
      for (k = 0; k < q; k++) if (!strcmp(ajust[k].chave, "continue_watching")) tem = 1;
      if (cw >= 0 && !tem && q < CAT_FIL_MAX) {
        memmove(ajust + 1, ajust, sizeof *ajust * (size_t)q);
        ajust[0] = fils[cw];
        q++;
      } }
    novasFils = ajust; }
  // EQUAL TO WHAT IS THERE: do not touch. The network-less reassembly runs on every sync and
  // on every row adjustment; when the result is the same set in the same
  // order, zeroing and rewriting the rows makes the home rebuild for nothing.
  if (q == nFils) {
    int igual = 1;
    for (k = 0; k < q && igual; k++)
      if (strcmp(novasFils[k].chave, fils[k].chave) ||
          strcmp(novasFils[k].base, fils[k].base) ||
          strcmp(novasFils[k].catId, fils[k].catId) ||
          novasFils[k].ini != fils[k].ini || novasFils[k].n != fils[k].n ||
          novasFils[k].estado != fils[k].estado) igual = 0;
    if (igual) { pthread_mutex_unlock(&pubTrava); return; }
  }
  nFils = 0;                 // see the note in catalogo.h: zero before touching
  for (k = 0; k < q; k++) {
    CatFileira f = novasFils[k];
    if (f.ini < 0 || f.ini > n || (f.n < 1 && !f.estado)) continue;
    if (f.ini + f.n > n) f.n = n - f.ini;
    fils[v++] = f;
  }
  nFils = v;
  // BUMPS THE REVISION whenever the rows changed. cat_definir_tudo and
  // cat_trocar_continuar already do this; without it here, cat_republicar_fileiras
  // (used by desc_remontar_fileiras on an order/collection/limit change without
  // network) swapped fils[] without telling anyone — and the home only noticed at the next
  // discovery publication. Now cat_revisao() is a correct guard of the
  // rows' state, used by sincronizarFileiras in home.c.
  catRevisao++; mudou();
  pthread_mutex_unlock(&pubTrava);
}

void cat_definir_tudo(const CatItem *lista, int qtd,
                      const CatFileira *novasFils, int nNovas) {
  if (qtd < 0 || qtd > CAT_MAX || (qtd > 0 && !lista)) return;
  // BLOCK SWAP, without in-place realloc.
  //
  // cat_definir runs on the discovery thread while the drawing reads itens[] on the main
  // thread. With realloc, the old block is FREED and the drawing starts reading
  // dead memory — that is how the app started dying in home_desenhar
  // as soon as the catalog grew from 40 to 303. While it was a static vector the
  // address never changed and the problem did not exist.
  //
  // The order of the three lines below is what makes this safe without a lock:
  // zeroing `n` first makes the drawing treat the catalog as empty for one
  // frame (it draws nothing), and only then do the pointer and the count go up. The
  // old block is NOT freed here: a reader may be inside it at this
  // instant. It dies in cat_quadro, when the current frame ends (see
  // aposentar, at the top).
  {
    int novoN = qtd > CAT_MAX ? CAT_MAX : qtd;
    CatItem *novo = malloc(sizeof(CatItem) * (size_t)(novoN > 0 ? novoN : 1));
    if (!novo) return;
    if (novoN > 0) memcpy(novo, lista, sizeof(CatItem) * (size_t)novoN);
    // ORDER history per row (tendencia.h), BEFORE the swap and over the
    // parameters — reads and writes a file, and after the swap `novo` may be
    // freed by a following publication.
    // Addon host art -> imdb, for the art reserve (#67).
    { int k; for (k = 0; k < novoN; k++) {
        if (novo[k].poster[0])   arte_reserva_registrar(novo[k].poster,   novo[k].imdb, 1);
        if (novo[k].backdrop[0]) arte_reserva_registrar(novo[k].backdrop, novo[k].imdb, 0); } }
    if (novasFils) {
      int k;
      for (k = 0; k < nNovas && k < CAT_FIL_MAX; k++) {
        CatFileira f = novasFils[k];
        if (f.ini < 0 || f.ini > novoN || (f.n < 1 && !f.estado)) continue;
        if (f.ini + f.n > novoN) f.n = novoN - f.ini;
        if (f.n > 0) tend_registrar(&f, novo);
      }
    }
    // The rows fall TOGETHER with `n`. They are windows (ini,n) over the item
    // vector; leaving the old ones standing for a frame while the vector swaps makes the
    // drawing read out of range.
    pthread_mutex_lock(&pubTrava);
    __atomic_store_n(&n, 0, __ATOMIC_RELEASE);
    nFils = 0;
    aposentar(itens);
    __atomic_store_n(&itens, novo, __ATOMIC_RELEASE);
    nAlocado = novoN;
    __atomic_store_n(&n, novoN, __ATOMIC_RELEASE);
    if (novasFils && nNovas > 0) {
      int k, q = nNovas > CAT_FIL_MAX ? CAT_FIL_MAX : nNovas;
      int v = 0;
      for (k = 0; k < q; k++) {
        CatFileira f = novasFils[k];
        // Cuts the window to what really remained. A catalog that answered
        // fewer items than expected would leave the row pointing to the
        // neighbor.
        if (f.ini < 0 || f.ini > n || (f.n < 1 && !f.estado)) continue;
        if (f.ini + f.n > n) f.n = n - f.ini;
        fils[v++] = f;
      }
      nFils = v;
    }
    // THE COMPLETE CYCLE ALSO DOES NOT BRING IT BACK. montar() calls
    // montarContinuar at the start and publishes here dozens of seconds later (the
    // manifests): a removal made in between would get through. See the same prune in
    // cat_trocar_continuar. The episode ranges it shifts are zeroed
    // right below anyway.
    podarContinuar(removidoVence, NULL);
    pthread_mutex_unlock(&pubTrava);
  }
  // Episodes of the previous catalog are not valid for the new one: the indices changed.
  nEps = 0;
  zerarFaixas(nAlocado);
  catRevisao++; mudou();
  (void)0;
  // Progress is by imdb and lives in progresso.c, so it survives the swap —
  // but it needs to be reapplied, because the new items were born zeroed. It is here
  // that an account row that previously matched nothing starts to match, when
  // its title enters the catalog.
  aplicarProgressoDoDisco();
}

// SWAPS ONLY THE "CONTINUAR ASSISTINDO" WINDOW (issue #38).
//
// The row was only redone inside montar(), in discovery's complete cycle. Outside it,
// nothing recomposed it: leaving the player updated the item's progress
// in place (cat_salvar_progresso_ep), but a title that ENTERED progress
// did not appear in the row and one that FINISHED did not leave it until the next
// cycle — the report's "does not update or takes long". The account's progress, which
// arrives through sync outside any cycle, fell into the same gap.
//
// The surgery is a block swap equal to cat_definir_tudo's: the row's window
// always stays at ini=0 (the two publication points put it there), so
// the new vector is [new items][rest of the collection from the end of the old
// window]. The following rows move `delta` positions in `ini` — windows are
// disjoint, so no other changes content. An emptied row leaves the
// list; a row that did not exist enters at position 0, where montar() would put it.
//
// Runs under pubTrava: discovery may be swapping the catalog at this very
// instant, and two simultaneous swaps would free the same block twice.
void cat_trocar_continuar(const CatItem *lista, int qtd) {
  CatFileira novas[CAT_FIL_MAX];
  CatItem *novo;
  int r, cw = -1, cwIni = 0, cwN = 0, delta, novoN, nv = 0;
  if (qtd < 0) qtd = 0;
  pthread_mutex_lock(&pubTrava);
  for (r = 0; r < nFils; r++)
    if (!strcmp(fils[r].chave, "continue_watching")) {
      cw = r; cwIni = fils[r].ini; cwN = fils[r].n; break;
    }
  delta = qtd - cwN;
  novoN = n + delta;
  if (novoN > CAT_MAX) { qtd -= novoN - CAT_MAX; delta = qtd - cwN; novoN = CAT_MAX; }
  if (novoN < 0) { pthread_mutex_unlock(&pubTrava); return; }
  novo = malloc(sizeof(CatItem) * (size_t)(novoN > 0 ? novoN : 1));
  if (!novo) { pthread_mutex_unlock(&pubTrava); return; }
  if (cwIni) memcpy(novo, itens, sizeof(CatItem) * (size_t)cwIni);
  if (qtd) memcpy(novo + cwIni, lista, sizeof(CatItem) * (size_t)qtd);
  if (n - cwIni - cwN > 0)
    memcpy(novo + cwIni + qtd, itens + cwIni + cwN,
           sizeof(CatItem) * (size_t)(n - cwIni - cwN));
  for (r = 0; r < nFils; r++) {
    CatFileira f = fils[r];
    if (r == cw) { f.n = qtd; }
    else if (f.ini >= cwIni + cwN) f.ini += delta;
    if (f.n < 1 && !f.estado) continue;
    novas[nv++] = f;
  }
  if (cw < 0 && qtd > 0 && nv < CAT_FIL_MAX) {
    memmove(novas + 1, novas, sizeof *novas * (size_t)nv);
    memset(&novas[0], 0, sizeof novas[0]);
    snprintf(novas[0].chave,  sizeof novas[0].chave,  "continue_watching");
    snprintf(novas[0].titulo, sizeof novas[0].titulo, "Continuar assistindo");
    snprintf(novas[0].tipo,   sizeof novas[0].tipo,   "movie");
    novas[0].ini = 0; novas[0].n = qtd;
    nv++;
  }
  __atomic_store_n(&n, 0, __ATOMIC_RELEASE);
  nFils = 0;
  aposentar(itens);
  __atomic_store_n(&itens, novo, __ATOMIC_RELEASE);
  nAlocado = novoN;
  __atomic_store_n(&n, novoN, __ATOMIC_RELEASE);
  memcpy(fils, novas, sizeof *novas * (size_t)nv);
  nFils = nv;
  // THE REDO DOES NOT BRING BACK WHAT WAS REMOVED. montarContinuar already filters,
  // but a thread that assembled BEFORE the removal and publishes AFTER it would pass the
  // old item; under the same lock as cat_tirar_continuar, either the removal already
  // marked (and the prune catches it here) or it comes afterwards (and removes by imdb).
  { int podados = podarContinuar(removidoVence, NULL);
    qtd -= podados; }
  pthread_mutex_unlock(&pubTrava);
  // The indices moved: no episode range is valid for the new item.
  nEps = 0;
  zerarFaixas(nAlocado);
  catRevisao++; mudou();
  aplicarProgressoDoDisco();
  printf("[cat] continuar assistindo refeita: %d item(ns)\n", qtd);
  fflush(stdout);
}

void cat_definir_episodios(int indiceItem, const CatEp *lista, int qtd) {
  int m = cat_n();
  if (!lista || qtd < 1 || m < 1) return;
  indiceItem = ((indiceItem % m) + m) % m;
  if (qtd > CAT_EP_MAX) qtd = CAT_EP_MAX;
  // Appends at the end of the common vector. Switching seasons several times accumulates, but
  // the CAT_EP_MAX ceiling holds it and the cost of compacting does not pay off.
  if (nEps + qtd > CAT_EP_MAX) {
    nEps = 0;
    // Invalidate the indices before reusing the storage: otherwise another
    // series starts showing the episodes of the work that was just loaded.
    memset(epQtd,0,(size_t)nAlocado*sizeof *epQtd);
    memset(epIni,0,(size_t)nAlocado*sizeof *epIni);
  }
  memcpy(&eps[nEps], lista, sizeof(CatEp) * (size_t)qtd);
  epIni[indiceItem] = nEps;
  epQtd[indiceItem] = qtd;
  nEps += qtd;
}

// Genres of an item, as a list of pieces separated by " · ". The first
// field is always "Filme"/"Programa de TV" and does not count as a genre.
static int compartilhaGenero(const CatItem *a, const CatItem *b) {
  const char *p = a->genero;
  int primeiro = 1;
  while (p && *p) {
    const char *sep = strstr(p, "\xc2\xb7");
    char termo[64];
    size_t n;
    if (!sep) break;
    p = sep + 2;
    while (*p == ' ') p++;
    sep = strstr(p, "\xc2\xb7");
    n = sep ? (size_t)(sep - p) : strlen(p);
    while (n && (p[n - 1] == ' ')) n--;
    if (n && n < sizeof termo) {
      memcpy(termo, p, n);
      termo[n] = 0;
      if (strstr(b->genero, termo)) return 1;
    }
    primeiro = 0;
    if (!sep) break;
  }
  (void)primeiro;
  return 0;
}

int cat_similares(int indice, int *saida, int max) {
  int m = cat_n(), i, k = 0;
  const CatItem *base;
  if (m < 1 || !saida || max < 1) return 0;
  indice = ((indice % m) + m) % m;
  base = &itens[indice];
  for (i = 0; i < m && k < max; i++) {
    if (i == indice) continue;
    if (base->tipo[0] && itens[i].tipo[0] && strcmp(base->tipo, itens[i].tipo)) continue;
    if (!compartilhaGenero(base, &itens[i])) continue;
    saida[k++] = i;
  }
  // With no genre in common the row would be empty; then it is worth more to show the
  // neighbors of the same type than to make the section vanish.
  for (i = 0; i < m && k < max; i++) {
    int j, ja = 0;
    if (i == indice) continue;
    for (j = 0; j < k; j++) if (saida[j] == i) { ja = 1; break; }
    if (ja) continue;
    if (base->tipo[0] && itens[i].tipo[0] && strcmp(base->tipo, itens[i].tipo)) continue;
    saida[k++] = i;
  }
  // Nota alta primeiro.
  { int a, b, t;
    for (a = 0; a < k; a++)
      for (b = a + 1; b < k; b++)
        if (itens[saida[b]].nota > itens[saida[a]].nota) {
          t = saida[a]; saida[a] = saida[b]; saida[b] = t;
        } }
  return k;
}
