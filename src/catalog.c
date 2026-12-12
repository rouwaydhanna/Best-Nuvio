#include "catalog.h"
#include "series_alias.h"
#include "trend.h"
#include "art_fallback.h"
// FRACO: os testes leves compilam catalog.c sozinho (tests/catcache.sh e
// cinco irmaos) e nao querem historico de ordem nenhum. No app inteiro
// trend.c define a de verdade e vence esta.
__attribute__((weak)) void tend_register(const CatRow *f, const CatItem *items) { (void)f; (void)items; }
__attribute__((weak)) int art_fallback_register(const char *url, const char *imdb, int poster) { (void)url; (void)imdb; (void)poster; return 1; }
#include "lang.h"
#include "discovery.h"
#include "progress.h"
// O cache em disco depende destes tres: data.h diz ONDE se pode gravar,
// session.h e profiles.h dizem DE QUEM e o que esta gravado. Ver a nota longa
// sobre pathCache mais abaixo.
#include "data.h"
#include "session.h"
#include "profiles.h"
#include <pthread.h>
#include <stdio.h>

static int sameTitle(const char *a, const char *b);
static int applyProgressOfDisk(void);

// --- QUEM PODE TROCAR O VETOR ------------------------------------------------
// Dois publicadores podem se encontrar: o fio da descoberta (cat_set_all)
// e o fio que refaz so a fileira "Continuar assistindo" (cat_swap_resume,
// ver desc_redo_resume). A trava e so ENTRE publicadores — o desenho
// nunca a pega e segue lendo pelo protocolo de ordem de escrita: `n` zera
// antes de o ponteiro trocar, e o bloco velho nao e liberado na hora.
static pthread_mutex_t pubLock = PTHREAD_MUTEX_INITIALIZER;
#include <string.h>
#include <stdlib.h>

// --- QUANDO O BLOCO VELHO PODE MORRER ----------------------------------------
// O bloco trocado fora morria na troca SEGUINTE. Isso protegia o leitor de UMA
// troca, e o desenho precisa de mais: ele pega `cat_item(i)->backdrop` no
// comeco do quadro e so o entrega a tex_obter_* mais adiante, e um quadro da C9
// passa de 100 ms. Duas trocas nesse meio — a publicacao por fileira do
// arranque, a montagem publicando junto do fio de "Continuar assistindo", ou
// um cat_append* de outro fio — e o bloco era liberado debaixo dele.
//
// Pior: eram TRES lixos (lixoTroca, lixoLote, lixoAcr), cada um liberado pela
// proxima troca DO SEU TIPO, e a guarda de "uma troca" nem sempre valia.
//
// O sintoma no campo (1.3.3, 1.4.1, 1.4.3, sempre logo depois de a home
// remontar com os catalogos dos addons):
//   [tex] decode falhou (Couldn't open ���̑C) tam=-1 magica=00000000: ���̑C
// `backdrop` e o PRIMEIRO campo do CatItem, entao o backdrop do item 0 — o
// destaque, o primeiro card de "Continuar assistindo" — e o primeiro byte do
// bloco, onde o alocador escreve os ponteiros dele depois do free. O cache de
// textura copiou esses bytes como caminho. tests/catvida.sh reproduz com ASan.
//
// Agora o bloco vai para uma lista unica e so e liberado por cat_frame(), no
// fio de desenho, quando o quadro em que ele foi trocado ja TERMINOU. O mais
// recente e mantido sempre, para quem le fora do desenho continuar com a
// folga de uma troca que ja tinha. O teto existe para a memoria nao crescer se
// o desenho parar de virar quadro; bate-lo e sinal de algo muito errado.
#define CAT_RETIRED_MAX 16
static CatItem *retired[CAT_RETIRED_MAX];
static int nRetired;

// Sob pubLock.
static void retire(CatItem *block) {
  if (!block) return;
  if (nRetired == CAT_RETIRED_MAX) {
    static int warned;
    if (!warned) {
      warned = 1;
      printf("[cat] %d blocks swapped without a frame flip; freeing the oldest\n",
             CAT_RETIRED_MAX);
      fflush(stdout);
    }
    free(retired[0]);
    memmove(retired, retired + 1,
            sizeof retired[0] * (size_t)(CAT_RETIRED_MAX - 1));
    nRetired--;
  }
  retired[nRetired++] = block;
}

// Roda no comeco do quadro, entao tudo que esta na lista foi trocado durante um
// quadro que ja acabou. Sobra so o mais recente (a folga de uma troca).
void cat_frame(void) {
  int k;
  pthread_mutex_lock(&pubLock);
  if (nRetired > 1) {
    for (k = 0; k < nRetired - 1; k++) free(retired[k]);
    retired[0] = retired[nRetired - 1];
    nRetired = 1;
  }
  pthread_mutex_unlock(&pubLock);
}

int cat_blocks_retired(void) {
  int q;
  pthread_mutex_lock(&pubLock);
  q = nRetired;
  pthread_mutex_unlock(&pubLock);
  return q;
}

// Alocado conforme chega, nao dimensionado por um numero chutado.
static CatItem *items;
static CatRow rows_[CAT_ROW_MAX];
static int nRows_;
static int nAllocated;
// 1 enquanto o catalogo na tela veio do cache em disco, e nao da rede desta
// sessao. Ver a nota em catalog.h.
static int cameOfCache;

// Garante espaco para `quero` itens. Devolve 0 se nao deu (e o chamador segue
// com o que ja tinha, que e melhor que perder tudo).
static void ensureTracks(int howmany);
static void resetTracks(int howmany);

static int ensureSpace(int want) {
  CatItem *new_one;
  int target;
  if (want <= nAllocated) return 1;
  if (want > CAT_MAX) want = CAT_MAX;
  target = nAllocated ? nAllocated * 2 : 64;
  while (target < want) target *= 2;
  new_one = realloc(items, sizeof(CatItem) * (size_t)target);
  if (!new_one) return 0;
  memset(new_one + nAllocated, 0, sizeof(CatItem) * (size_t)(target - nAllocated));
  items = new_one;
  nAllocated = target;
  return 1;
}
static char dirRecording[512];

// Episodios de todos os titulos num vetor unico, com faixa por titulo. Uma
// matriz [titulo][episodio] gastaria memoria pelo pior caso em 40 titulos dos
// quais a maioria e filme e nao tem episodio nenhum.
// 1200 e nao 600: uma serie longa (novela, anime) estourava o vetor e a
// resposta ao estouro era ZERAR a faixa de episodios de TODOS os titulos —
// abrir uma serie grande apagava os episodios das outras telas visitadas.
// Sao ~200 B por CatEp: dobrar custa ~120 KB, metade do problema resolvido.
#define CAT_EP_MAX 1200
static CatEp eps[CAT_EP_MAX];
// Faixas de episodio por titulo, do mesmo tamanho do vetor de itens — que
// agora cresce, entao estes tambem.
static int  *epIni, *epCount, nEps;
// SOBE A CADA TROCA DO CATALOGO INTEIRO. Quem guarda um indice (a pagina de
// detalhe guarda) precisa saber que ele deixou de valer — e, no caso dos
// episodios, que a faixa dele foi ZERADA junto e ninguem vai repedir sozinho.
static unsigned catRevision;
// SOBE A CADA MUDANCA EM ITEM, e nao so na troca do bloco: marca de lista
// (inList), progresso, item acrescentado ou substituido. Existe para quem
// mostra uma LISTA DERIVADA do catalogo (o painel de Salvos) poder perguntar
// "mudou alguma coisa?" em O(1) por quadro, em vez de comparar a contagem e o
// primeiro item — o retrato que o painel usava nao via mudanca de marca e,
// quando disparava, a reconstrucao percorria o catalogo inteiro (2000 itens
// de 15 KB cada, um desencontro de cache por item no ARM da TV). Atomico: a
// descoberta escreve de outro fio. Ver cat_revision_items em catalog.h.
static unsigned catChanges;
static void changed(void) { __atomic_add_fetch(&catChanges, 1u, __ATOMIC_RELEASE); }

// O progresso de reproducao e uma posicao, nao uma prova de que o titulo foi
// marcado como assistido. O historico do Trakt fica separado, por identidade
// estavel, para que uma troca do catalogo nao transforme indice em identidade
// e para que um progresso alto nao masque um historico real conhecido.
typedef struct {
  char imdb[32];
  char kind[8];
  int known;
  int watched;
} CatHistory;

// 2026-12-09: its own cap, no longer CAT_MAX. The table now holds the WHOLE
// Trakt watched history (trakt_watched.c: every watched movie and every finished
// show), which has nothing to do with how many items the catalog shows.
#define CAT_HIST_MAX 12000
#define CAT_HIST_SLOTS 32768   /* hash index, power of two, > 2x the cap */
static CatHistory history[CAT_HIST_MAX];
static int nHistory;
// Index by (id, tipo): the Home asks this for every poster on every frame (the
// watched check), and a linear sweep over thousands of titles per card was
// too much for the TV's ARM. 0 = empty slot, else position + 1. Entries are
// only ever appended, so no deletion. Writers (the Trakt worker and the UI
// thread) take the lock; readers don't, because a slot is published only
// after its entry is complete.
static int historyIx[CAT_HIST_SLOTS];
static pthread_mutex_t historyLock = PTHREAD_MUTEX_INITIALIZER;

static void id_base(const char *origin, char *dest, size_t size) {
  if (!dest || size == 0) return;
  prog_content_id(dest, (unsigned)size, origin, NULL, NULL);
}

static const char *kind_base(const char *kind) {
  if (kind && (!strcmp(kind, "series") || !strcmp(kind, "show"))) return "series";
  return "movie";
}

static unsigned history_hash(const char *id, const char *kind) {
  unsigned h = 2166136261u;
  for (; *id; id++) { h ^= (unsigned char)*id; h *= 16777619u; }
  h ^= (unsigned char)kind[0];
  h *= 16777619u;
  return h & (CAT_HIST_SLOTS - 1);
}

static int history_pos(const char *imdb, const char *kind, int create) {
  char id[32];
  const char *tb = kind_base(kind);
  unsigned h;
  int k, pos = -1;
  id_base(imdb, id, sizeof id);
  if (!id[0]) return -1;
  if (create) pthread_mutex_lock(&historyLock);
  for (h = history_hash(id, tb); (k = __atomic_load_n(&historyIx[h], __ATOMIC_ACQUIRE)) != 0;
       h = (h + 1) & (CAT_HIST_SLOTS - 1))
    if (!strcmp(history[k - 1].imdb, id) && !strcmp(history[k - 1].kind, tb)) { pos = k - 1; break; }
  if (pos < 0 && create && nHistory < CAT_HIST_MAX) {
    pos = nHistory;
    snprintf(history[pos].imdb, sizeof history[pos].imdb, "%s", id);
    snprintf(history[pos].kind, sizeof history[pos].kind, "%s", tb);
    history[pos].known = 0;
    nHistory++;
    __atomic_store_n(&historyIx[h], pos + 1, __ATOMIC_RELEASE);
  }
  if (create) pthread_mutex_unlock(&historyLock);
  return pos;
}

// Leitura interna da modal: -1 = historico ainda nao consultado, 0 = nao
// visto confirmado, 1 = visto confirmado.
int cat_history_state_id(const char *imdb, const char *kind);
void cat_history_set_id(const char *imdb, const char *kind, int watched);
int cat_history_state_item(int idx_) {
  const CatItem *it = cat_item(idx_);
  if (!it || !it->imdb[0]) return -1;
  return cat_history_state_id(it->imdb, it->kind);
}

// A MESMA LEITURA POR ID, para quem nao tem indice: o menu aberto pelo painel
// de Salvos fala de um titulo que pode nao estar no catalogo (veio so da lista
// local, ver saved_panel.c). A tabela ja e por IMDb + tipo; o indice acima so
// servia para chegar nesses dois campos.
int cat_history_state_id(const char *imdb, const char *kind) {
  int p;
  if (!imdb || !imdb[0]) return -1;
  p = history_pos(imdb, kind ? kind : "movie", 0);
  return p >= 0 && history[p].known ? history[p].watched : -1;
}

// IS THIS CARD WATCHED? One answer for the Home check, the title page's eye
// and the poster menu. Finished progress on this TV, or the watched history
// (Trakt, the Nuvio account, a mark made here) under the card's id or its
// TMDB id: TMDB-based rows key their cards "tmdb:<n>", and Roro's The
// Godfather / Breaking Bad had no check on 1.5.99 because only the IMDb id
// was looked up.
int cat_item_watched(const CatItem *c) {
  if (!c || !c->imdb[0]) return 0;
  if (c->progress >= 90) return 1;
  if (cat_history_state_id(c->imdb, c->kind) == 1) return 1;
  if (c->imdbSource[0] && cat_history_state_id(c->imdbSource, c->kind) == 1) return 1;
  if (c->tmdb > 0 && strncmp(c->imdb, "tmdb:", 5)) {
    char alt[32];
    snprintf(alt, sizeof alt, "tmdb:%ld", c->tmdb);
    if (cat_history_state_id(alt, c->kind) == 1) return 1;
  }
  return 0;
}

// Sets the history under the card's id and its TMDB id, right away. Used by
// the mark/unmark gestures so the check follows the press at once.
void cat_item_set_watched(const CatItem *c, int watched) {
  if (!c || !c->imdb[0]) return;
  cat_history_set_id(c->imdb, c->kind, watched);
  if (c->tmdb > 0 && strncmp(c->imdb, "tmdb:", 5)) {
    char alt[32];
    snprintf(alt, sizeof alt, "tmdb:%ld", c->tmdb);
    cat_history_set_id(alt, c->kind, watched);
  }
}

// Atualiza o retrato de historico somente depois de uma resposta 2xx do
// Trakt. A chave e o IMDb sem sufixo de episodio, nunca o indice do vetor.
void cat_history_set_id(const char *imdb, const char *kind, int watched) {
  int p = history_pos(imdb, kind, 1);
  if (p < 0) return;
  history[p].watched = watched ? 1 : 0;
  history[p].known = 1;
}

// Compatibilidade para chamadores antigos que so conhecem o IMDb. A serie e
// inferida do proprio catalogo quando possivel; o sufixo de episodio e o
// fallback para itens que ainda nao entraram no vetor.
const char *cat_kind_by_imdb(const char *imdb) {
  int i = cat_index_by_imdb(imdb);
  if (i >= 0 && cat_item(i)) return cat_item(i)->kind;
  return (imdb && strchr(imdb, ':')) ? "series" : "movie";
}

// Quantas faixas ja existem. Sem este numero nao da para zerar SO a cauda nova,
// e era por nao existir que a funcao abaixo zerava tudo.
static int nTracks;

// CRESCER O VETOR NAO PODE APAGAR OS EPISODIOS DE QUEM JA ESTAVA NELE.
//
// Esta funcao fazia memset no vetor INTEIRO, e e chamada por cat_append e
// pelo append em lote — dois caminhos que so ADICIONAM ao fim e NAO mexem no
// indice de ninguem. O efeito, medido na C9: a pagina de detalhe de "Os
// Aspones" publicava os 7 episodios aos 13,8 s (`[desc] ... 7 episodios
// publicados`, `[t] episodios na tela`), o proximo titulo que a descoberta
// acrescentava zerava epCount de todo mundo, e a secao de episodios sumia da
// pagina — com o D-pad pulando de "Temporadas" direto para as abas, porque
// secao com zero colunas e intransponivel (focus.c). O dono via a pagina de uma
// serie sem lugar nenhum onde ver os episodios.
//
// Quem PRECISA invalidar tudo e cat_set_all, onde os indices realmente
// mudam — e la a chamada e explicita, logo abaixo de `nEps = 0`.
static void ensureTracks(int howmany) {
  int *a, *b;
  if (howmany < 1) return;
  a = realloc(epIni, sizeof(int) * (size_t)howmany);
  b = realloc(epCount, sizeof(int) * (size_t)howmany);
  if (a) epIni = a;
  if (b) epCount = b;
  // realloc NAO inicializa o que cresceu: a cauda nova sai com lixo, e um
  // epCount de lixo faz cat_episode ler fora do vetor de episodios.
  if (howmany > nTracks) {
    size_t new_ones = (size_t)(howmany - nTracks);
    if (epIni) memset(epIni + nTracks, 0, sizeof(int) * new_ones);
    if (epCount) memset(epCount + nTracks, 0, sizeof(int) * new_ones);
  }
  nTracks = howmany;
}

// Troca de catalogo: os indices mudaram e nenhuma faixa antiga vale.
static void resetTracks(int howmany) {
  nTracks = 0;
  ensureTracks(howmany);
}
static int n = 0;

// Copia o campo ate o proximo '|' (ou fim de linha), sem estourar o destino.
static const char *field(const char *p, char *dest, size_t size) {
  size_t k = 0;
  while (*p && *p != '|' && *p != '\n') {
    if (k + 1 < size) dest[k++] = *p;
    p++;
  }
  dest[k] = 0;
  return (*p == '|') ? p + 1 : p;
}

int cat_load(const char *dirArt) {
  char path_str[600];
  snprintf(path_str, sizeof path_str, "%s/catalogo.txt", dirArt);
  FILE *f = fopen(path_str, "r");
  if (!f) { printf("catalog: %s missing, going on without it\n", path_str); return 0; }

  char line[2048];
  n = 0;
  while (n < CAT_MAX && ensureSpace(n + 1) && fgets(line, sizeof line, f)) {
    if (line[0] == '\n' || line[0] == '#') continue;
    CatItem *it = &items[n];
    char rel[512];
    const char *p = line;
    p = field(p, rel, sizeof rel);
    // os caminhos no arquivo sao relativos a pasta de arte
    if (rel[0]) snprintf(it->backdrop, sizeof it->backdrop, "%s/%s", dirArt, rel);
    else it->backdrop[0] = 0;
    snprintf(it->backdropCatalog, sizeof it->backdropCatalog, "%s", it->backdrop);
    p = field(p, rel, sizeof rel);
    if (rel[0]) snprintf(it->poster, sizeof it->poster, "%s/%s", dirArt, rel);
    else it->poster[0] = 0;
    p = field(p, rel, sizeof rel);
    if (rel[0]) snprintf(it->logo, sizeof it->logo, "%s/%s", dirArt, rel);
    else it->logo[0] = 0;
    p = field(p, it->title_text, sizeof it->title_text);
    p = field(p, it->genre_name, sizeof it->genre_name);
    // O catalogo do pacote guarda o genero JA COMPOSTO e em ingles
    // ("Filme  ·  Science Fiction  ·  Action"). Traduz cada pedaco entre os
    // separadores; o primeiro ("Filme"/"Programa de TV") ja vem em portugues e
    // atravessa a tabela sem mudanca. Feito aqui, na leitura, porque `genero` e
    // lido por varias telas e traduzir no desenho deixaria cada uma resolver
    // por conta propria.
    { char out2[sizeof it->genre_name]; size_t o = 0;
      const char *q = it->genre_name;
      const char *SEP = "  \xc2\xb7  ";
      while (*q && o + 1 < sizeof out2) {
        const char *sp = strstr(q, SEP);
        char part[64]; size_t n = sp ? (size_t)(sp - q) : strlen(q);
        const char *pt;
        if (n >= sizeof part) n = sizeof part - 1;
        memcpy(part, q, n); part[n] = 0;
        // O PRIMEIRO PEDACO NAO E GENERO, e por isso nao pode ir por
        // desc_genre_pt. Ele e o rotulo do tipo, e o pacote ja o guarda em
        // PORTUGUES ("Filme  ·  Science Fiction"): desc_genre_pt so sabe
        // ingles->portugues e, com o ingles ligado, devolve tudo intacto. O
        // resultado era "Programa de TV  ·  Action  ·  Adventure" numa
        // interface inteira em ingles — generos certos, so o tipo em
        // portugues. Relatado numa OLED48A2PUA e reproduzido aqui.
        // i18n() e quem tem as chaves Filme->Movie e Programa de TV->TV Show.
        pt = o ? desc_genre_pt(part) : i18n(part);
        o += (size_t)snprintf(out2 + o, sizeof out2 - o, "%s%s",
                              o ? SEP : "", pt);
        if (!sp) break;
        q = sp + strlen(SEP);
      }
      if (o) snprintf(it->genre_name, sizeof it->genre_name, "%s", out2); }
    p = field(p, it->meta, sizeof it->meta);
    p = field(p, it->age_rating, sizeof it->age_rating);
    field(p, it->synopsis, sizeof it->synopsis);
    it->imdb[0] = 0;
    snprintf(it->kind, sizeof it->kind, "movie");
    n++;
  }
  fclose(f);

  // ids.txt e um arquivo A PARTE, uma linha "tt1234567<TAB>movie|series" por
  // titulo, na mesma ordem. Ficou fora de catalogo.txt para nao mexer na ordem
  // das colunas de um arquivo que ja tem parser e dados. Sem ele o app roda
  // igual, so nao consegue perguntar fontes aos addons.
  snprintf(path_str, sizeof path_str, "%s/ids.txt", dirArt);
  f = fopen(path_str, "r");
  if (f) {
    int i = 0;
    while (i < n && fgets(line, sizeof line, f)) {
      char *tab = strchr(line, '\t');
      char *end_pos;
      if (tab) {
        *tab = 0;
        snprintf(items[i].kind, sizeof items[i].kind, "%s", tab + 1);
        end_pos = items[i].kind + strlen(items[i].kind);
        while (end_pos > items[i].kind && (end_pos[-1] == '\n' || end_pos[-1] == '\r')) *--end_pos = 0;
      }
      snprintf(items[i].imdb, sizeof items[i].imdb, "%s", line);
      { char *e = items[i].imdb + strlen(items[i].imdb);
        while (e > items[i].imdb && (e[-1] == '\n' || e[-1] == '\r')) *--e = 0; }
      i++;
    }
    fclose(f);
    printf("catalog: %d ids\n", i);
  }

  // Elenco vem num arquivo separado, uma linha por titulo, na mesma ordem:
  // "nome~papel~foto;nome~papel~foto|direcao". Separado porque tem tamanho bem
  // diferente do resto e mudaria a linha do catalogo a cada ator a mais.
  snprintf(path_str, sizeof path_str, "%s/elenco.txt", dirArt);
  FILE *fe = fopen(path_str, "r");
  if (fe) {
    for (int i = 0; i < n && fgets(line, sizeof line, fe); i++) {
      char *bar = strchr(line, '|');
      if (bar) {
        *bar = 0;
        char *d = bar + 1, *end_pos = d + strlen(d);
        while (end_pos > d && (end_pos[-1] == '\n' || end_pos[-1] == '\r')) *--end_pos = 0;
        snprintf(items[i].direction, sizeof items[i].direction, "%s", d);
      }
      char *p2 = line;
      while (*p2 && items[i].nCast < CAT_CAST_MAX) {
        char *pv = strchr(p2, ';');
        if (pv) *pv = 0;
        char *t1 = strchr(p2, '~');
        if (t1) {
          *t1 = 0;
          char *t2 = strchr(t1 + 1, '~');
          if (t2) *t2 = 0;
          int k = items[i].nCast;
          snprintf(items[i].cast[k].name_str, 64, "%s", p2);
          desc_undo_entities(items[i].cast[k].name_str);
          snprintf(items[i].cast[k].role, 64, "%s", t1 + 1);
          if (t2 && t2[1] && t2[1] != '\n')
            snprintf(items[i].cast[k].photo, 512, "%s/%s", dirArt, t2 + 1);
          items[i].nCast++;
        }
        if (!pv) break;
        p2 = pv + 1;
      }
    }
    fclose(fe);
  }

  // extra.txt: "nota|logoProv|nomeProv|progresso|temporada|episodio|remainingMin", na
  // mesma ordem. O progresso entrou como QUARTA coluna para nao invalidar
  // arquivos antigos: faltando, o campo fica 0 e a barra some, que e o
  // comportamento certo para quem nunca comecou o titulo.
  snprintf(path_str, sizeof path_str, "%s/extra.txt", dirArt);
  FILE *fx = fopen(path_str, "r");
  if (fx) {
    for (int i = 0; i < n && fgets(line, sizeof line, fx); i++) {
      char c1[32] = "", c2[512] = "", c3[64] = "", c4[16] = "";
      char c5[16] = "", c6[16] = "", c7[16] = "";
      const char *q = line;
      q = field(q, c1, sizeof c1);
      q = field(q, c2, sizeof c2);
      q = field(q, c3, sizeof c3);
      q = field(q, c4, sizeof c4);
      q = field(q, c5, sizeof c5);
      q = field(q, c6, sizeof c6);
      field(q, c7, sizeof c7);
      items[i].rating = atoi(c1);
      // PROGRESSO E MINUTOS RESTANTES NAO ENTRAM, e as colunas ficam para nao
      // invalidar o arquivo de quem ainda o gera.
      //
      // extra.txt e um retrato do acervo de QUEM EMPACOTOU, e a quarta coluna e
      // o quanto ELE assistiu de cada titulo. Num pacote distribuido isso vira
      // barra de progresso em filme que a pessoa nunca abriu — e, junto com a
      // fileira de reserva da home, "Continuar assistindo" cheio de titulo de
      // estranho no primeiro arranque. E o issue #19, e e a mesma classe do
      // art/collections.json que saiu do .ipk: dado do empacotador exibido como
      // se fosse do usuario.
      //
      // O progresso de verdade chega logo abaixo, de progress.c, e depois da
      // conta e do Trakt pelo sync. Temporada e episodio ficam: sao metadados do
      // titulo (qual episodio o pacote descreve), nao consumo de ninguem.
      (void)c4; (void)c7;
      items[i].season = atoi(c5);
      items[i].episode2  = atoi(c6);
      if (c2[0]) snprintf(items[i].provLogo, sizeof items[i].provLogo, "%s/%s", dirArt, c2);
      snprintf(items[i].provName, sizeof items[i].provName, "%s", c3);
    }
    fclose(fx);
  }

  // Progresso gravado NESTE app (progress.c). Vem depois de extra.txt de
  // proposito — o que se assistiu aqui e mais recente que o retrato trazido do
  // app web.
  { int applied = applyProgressOfDisk();
    if (applied) printf("catalog: %d progresses from this app\n", applied); }

  // episodios.txt: "indice|temporada|episodio|nome|duracao|data|sinopse".
  // Indice na frente porque so parte dos titulos tem episodio — uma linha por
  // titulo, como nos outros arquivos, desperdicaria a maioria das linhas.
  snprintf(path_str, sizeof path_str, "%s/episodios.txt", dirArt);
  { FILE *fe2 = fopen(path_str, "r");
    nEps = 0;
    resetTracks(nAllocated);   // carga do zero: nenhuma faixa antiga vale
    if (fe2) {
      while (nEps < CAT_EP_MAX && fgets(line, sizeof line, fe2)) {
        char c1[8], c2[8], c3[8];
        const char *q = line;
        int target;
        CatEp *ep = &eps[nEps];
        memset(ep, 0, sizeof *ep);
        q = field(q, c1, sizeof c1);
        target = atoi(c1);
        if (target < 0 || target >= n) continue;
        q = field(q, c2, sizeof c2);
        q = field(q, c3, sizeof c3);
        ep->season = atoi(c2);
        ep->episode2  = atoi(c3);
        q = field(q, ep->name_str, sizeof ep->name_str);
        q = field(q, ep->duration, sizeof ep->duration);
        q = field(q, ep->data, sizeof ep->data);
        q = field(q, ep->synopsis, sizeof ep->synopsis);
        { char rel[512] = "";
          field(q, rel, sizeof rel);
          if (rel[0]) snprintf(ep->thumb, sizeof ep->thumb, "%s/%s", dirArt, rel); }
        if (!epCount[target]) epIni[target] = nEps;
        epCount[target]++;
        nEps++;
      }
      fclose(fe2);
      printf("catalog: %d episodes\n", nEps);
    }
  }

  int withCast = 0;
  for (int i = 0; i < n; i++) if (items[i].nCast) withCast++;
  printf("catalog: %d titles, %d with cast (item0: %d actors, dir='%s')\n",
         n, withCast, n ? items[0].nCast : 0, n ? items[0].direction : "");
  return n;
}

// --- CACHE EM DISCO ----------------------------------------------------------
//
// Ver a nota em catalog.h. O cabecalho carrega a versao E o sizeof(CatItem):
// e o sizeof que protege de verdade, porque acrescentar um campo na struct
// muda o layout sem que ninguem se lembre de subir a versao a mao.
// SO O PROTOTIPO, e nao #include "settings.h": aquele cabecalho puxa
// <SDL2/SDL.h>, e catalog.c e compilado sem SDL por tests/catcache.sh — que e
// justamente o teste deste cache. Incluir o cabecalho troca um teste leve por
// um que precisa da biblioteca grafica inteira para conferir um fwrite.
int settings_lang_english(void);

#define CACHE_MAGIC  0x4E56434Bu   /* "NVCK" */
// VERSAO 2: o cabecalho passou a carregar a identidade do dono. Subir a versao
// nao e formalidade — um arquivo da versao 1 lido com esta struct daria um
// usuario de lixo e um perfil de lixo, e a comparacao abaixo o recusaria por
// acaso em vez de por regra.
// VERSAO 3: o cabecalho passou a carregar o IDIOMA. `CatItem.genero` guarda o
// rotulo do tipo JA TRADUZIDO ("Programa de TV · Drama"), montado na hora de
// analisar — e o cache grava o CatItem inteiro. Sem este campo, uma home
// gravada em portugues continuava dizendo "Programa de TV" e "Filme" depois de
// a pessoa mudar para ingles, para sempre, enquanto o resto da tela (que passa
// por i18n a cada desenho) ja estava traduzido. Relatado numa OLED48A2PUA.
// VERSAO 4: CatItem.elenco cresceu de 6 para CAT_CAST_MAX (12) no issue #94.
// O cabecalho ja grava sizeof(CatItem) e recusaria o arquivo por tamanho — a
// versao sobe mesmo assim para o motivo da recusa ser o campo novo, e nao um
// "tamanho diferente" que ninguem lembra de onde veio.
// VERSAO 6: o vinculo do Trakt passou a ser POR PERFIL (trakt_auth.c). Ate a 5
// o perfil 2 sem Trakt proprio usava o do perfil 1, e o cache gravado com o
// perfil 2 guarda a watchlist, o "continuar" e as listas do Trakt do 1 com o
// cabecalho dizendo "perfil 2" — a identidade confere e a home do 2 abriria
// com o Trakt do 1 ate a rede substituir. O formato NAO mudou: um arquivo da 5
// com perfil 1 continua certo (era o dono daquele Trakt) e e aceito, para o
// perfil 1 nao pagar um arranque sem cache por nada; o de qualquer outro
// perfil e recusado e apagado.
#define CACHE_VERSION 6
#define CACHE_VERSION_SO_P1 5

typedef struct {
  unsigned magic, version, sizeItem, sizeRow;
  int nItems, nRows;
  // DE QUEM E ESTE CACHE. Ver a nota de cat_erase_cache em catalog.h: sem
  // estes dois campos, a primeira abertura depois de trocar de conta ou de
  // perfil mostrava a home da ANTERIOR — watchlist, continuar assistindo e o
  // feed de amigos com nome e avatar — ate a rede substituir. E nao e so
  // estetico: cada CatRow leva `base[600]`, campo desse tamanho porque o
  // Xperience embute um JWT no CAMINHO (ver catalog.h). O arquivo carrega
  // credencial de addon do usuario anterior.
  char user[64];   // `sub` do JWT; "" quando deslogado
  int  profile;        // profiles_active()
  int  english;        // settings_lang_english() quando o arquivo foi escrito
} CacheCab;

// Quem esta logado AGORA. Chamada nas duas pontas — gravar e ler — e por isso o
// arquivo so e aceito por quem o escreveu.
//
// `sub` e nao o token: o access_token ROTACIONA na renovacao, e chavear por ele
// faria a mesma pessoa perder o cache toda vez que a sessao se renovasse.
static void identityCurrent(char *usr, size_t size, int *profile) {
  const char *u = session_user();
  snprintf(usr, size, "%s", u ? u : "");
  *profile = profiles_active();
}

// Ultima pasta em que o cache foi procurado ou gravado. Existe so para
// cat_erase_cache, que e chamada do logout e nao tem `dirArt` nenhum na mao.
//
// Sem trava, e de proposito: data_dir() nao muda depois de data_start,
// entao o fio da descoberta reescreve aqui sempre os MESMOS bytes que o fio
// principal ja escreveu no arranque. Uma trava protegeria uma escrita que nao
// muda nada — e o unico caso em que o valor difere, data_dir() vazia, e o
// aparelho onde nada e gravavel e portanto nao ha cache nenhum em disputa.
static char dirCache[512];

// A PASTA GRAVAVEL GANHA DE `dirArt`, E A ESCOLHA MORA AQUI E NAO NOS
// CHAMADORES.
//
// `dirArt` e o PACOTE. No alvo Tizen ele e /app/art, que vem de
// --preload-file (tools/tizen.sh) e portanto e MEMFS: RAM, apagada a cada
// recarga. Gravar la NAO FALHA — o fopen devolve um FILE*, o fwrite escreve, o
// rename funciona, e nada disso sobrevive a fechar o app. O efeito medido e que
// no Tizen este cache nunca existiu na pratica: toda abertura refazia os ~30
// pedidos e esperava os 14,5 s que a nota de catalog.h registra.
//
// O app ja resolveu isto uma vez para o cache de ARTE — src/main.c aponta
// tex_cache_dir para data_dir()/cache pelo mesmo motivo e com a mesma nota.
//
// Aqui a regra fica DENTRO do modulo, e nao nos chamadores, porque o leitor
// (home.c) e o escritor (discovery.c) sao arquivos diferentes: corrigindo num
// so, os dois passariam a discordar sobre onde o arquivo esta, que e pior que o
// defeito. Assim as duas pontas mudam juntas por construcao.
//
// ORDEM DE ARRANQUE, que e o que faz isto funcionar: data_start roda em
// main.c ANTES de app_start, e e app_start quem chama home_start e
// portanto cat_read_cache. data_dir() ja e valido na leitura.
//
// `data_dir()` pode ser "" quando nenhum candidato aceitou escrita (ver
// src/data.h) — nesse caso volta-se ao comportamento de sempre.
static void pathCache(const char *dirArt, char *dst, size_t size) {
  const char *d = data_dir();
  if (!d || !*d) d = (dirArt && *dirArt) ? dirArt
                                           : (dirCache[0] ? dirCache : ".");
  if (d != dirCache) snprintf(dirCache, sizeof dirCache, "%s", d);
  snprintf(dst, size, "%s/catalogo-rede.bin", d);
}

// GRAVAR BINARIO POR FORA DE data_write, DE PROPOSITO E COM AS CONTAS FEITAS.
//
// data_write mede o conteudo com strlen (ver src/data.h) e portanto para no
// primeiro zero — inutil para um despejo de struct. Mas ela nao e so um fwrite:
// ela tambem toma a trava do sistema de arquivos e marca a descarga. Quem grava
// por fora fica devendo as duas, e as duas importam justamente no alvo para
// onde este arquivo esta se mudando:
//
//   TRAVA — cat_write_cache roda no FIO DA DESCOBERTA. No WASM o sistema de
//   arquivos e uma estrutura JavaScript compartilhada entre os workers e NAO e
//   segura entre fios; o sintoma medido em data.c de ignorar isso foi o app
//   inteiro CONGELAR, sem erro nenhum, com o fio de sync escrevendo enquanto o
//   laco principal descarregava. Despejar 1,7 MB de catalogo e esse cenario.
//
//   DESCARGA — no Emscripten o fclose so mexe no IDBFS em RAM. Quem leva o
//   arquivo ao IndexedDB e data_sync(), no laco principal, e ela so faz
//   algo quando alguem marcou sujo. Sem data_mark_dirty aqui, trocar de pasta
//   nao resolveria nada: o cache continuaria morrendo ao fechar, so que numa
//   pasta diferente.
//
// Estas tres funcoes publicas de data.h nao tinham NENHUM chamador ate agora
// (tex_cache.c grava sem elas); as travas internas equivalentes ja rodam dentro
// de data_write e de data_sync, entao o mecanismo esta vivo — o que
// faltava era alguem de fora usa-lo.
//
// SUJO PESADO (0) e nao leve (1), ao contrario do cache de imagens: este
// arquivo e escrito UMA vez por sessao, quando o catalogo completo chega
// (~14,5 s depois de abrir), e nao a cada quadro. O atraso do leve e de 15 s —
// o bastante para o dono fechar o app logo depois de a home assentar e perder
// exatamente o que este cache existe para guardar. Uma descarga a mais por
// sessao e o preco, e ela ainda pega carona na proxima escrita do sync.
//
// Fora do Emscripten as tres sao no-op dentro de data.c; mante-las fora do
// build nativo evita arrastar data.c para testes que so querem o catalogo.
#ifdef __EMSCRIPTEN__
#define CACHE_FS_LOCK()   data_fs_lock()
#define CACHE_FS_FREE()  data_fs_free()
#define CACHE_MARK_DIRTY() data_mark_dirty(0)
#else
#define CACHE_FS_LOCK()   ((void)0)
#define CACHE_FS_FREE()  ((void)0)
#define CACHE_MARK_DIRTY() ((void)0)
#endif

int cat_erase_cache(void) {
  char path_str[600];
  int was;
  pathCache(NULL, path_str, sizeof path_str);
  CACHE_FS_LOCK();
  was = (remove(path_str) == 0);
  CACHE_FS_FREE();
  // A REMOCAO TAMBEM PRECISA SER DESCARREGADA. No Tizen apagar so do IDBFS em
  // RAM deixa o arquivo intacto no IndexedDB, e ele volta inteiro na proxima
  // abertura — um logout que nao apagou nada, com a aparencia de ter apagado.
  if (was) {
    CACHE_MARK_DIRTY();
    printf("[cat] catalog cache erased\n");
    fflush(stdout);
  }
  return was;
}

// Chamado pela descoberta quando o catalogo COMPLETO da rede substitui o do
// cache. A partir daqui a tela ja e a desta sessao.
void cat_cache_replaced(void) { cameOfCache = 0; }

int cat_write_cache_if_identity(const char *dirArt, const char *ownerExpected,
                                   int profileExpected) {
  char path_str[600], tmp[620];
  CacheCab c;
  FILE *f;
  if (n < 1 && nRows_ < 1) return 0;
  pathCache(dirArt, path_str, sizeof path_str);
  // Grava num temporario e renomeia: quem le na proxima abertura nunca pega
  // arquivo pela metade se o app for fechado no meio da escrita.
  snprintf(tmp, sizeof tmp, "%s.tmp", path_str);
  // Zerar o cabecalho INTEIRO antes de preencher: `usuario` tem 64 bytes e o
  // `sub` usa 36. Sem isto o resto seria lixo de pilha, e o arquivo deixaria de
  // ser identico para o mesmo estado — o que torna qualquer conferencia byte a
  // byte impossivel e vaza pedaco de pilha para o disco.
  memset(&c, 0, sizeof c);
  c.magic = CACHE_MAGIC; c.version = CACHE_VERSION;
  c.english = settings_lang_english();
  c.sizeItem = (unsigned)sizeof(CatItem);
  c.sizeRow = (unsigned)sizeof(CatRow);
  c.nItems = n; c.nRows = nRows_;
  identityCurrent(c.user, sizeof c.user, &c.profile);
  if (!ownerExpected || strcmp(c.user, ownerExpected) || c.profile != profileExpected)
    return 0;
  CACHE_FS_LOCK();
  f = fopen(tmp, "wb");
  if (!f) { CACHE_FS_FREE(); return 0; }
  if (fwrite(&c, sizeof c, 1, f) != 1 ||
      fwrite(items, sizeof(CatItem), (size_t)n, f) != (size_t)n ||
      (nRows_ > 0 &&
       fwrite(rows_, sizeof(CatRow), (size_t)nRows_, f) != (size_t)nRows_)) {
    fclose(f); remove(tmp); CACHE_FS_FREE(); return 0;
  }
  fclose(f);
  // A profile/account switch during serialization must not publish the old
  // catalogue under the new private identity.
  { char ownerNow[sizeof c.user]; int profileNow;
    identityCurrent(ownerNow, sizeof ownerNow, &profileNow);
    if (strcmp(ownerNow, ownerExpected) || profileNow != profileExpected) {
      remove(tmp); CACHE_FS_FREE(); return 0;
    }
  }
  if (rename(tmp, path_str) != 0) { remove(tmp); CACHE_FS_FREE(); return 0; }
  CACHE_FS_FREE();
  CACHE_MARK_DIRTY();
  printf("[cat] cache written to %s: %d titles, %d rows\n",
         path_str, n, nRows_);
  fflush(stdout);
  return 1;
}

int cat_write_cache(const char *dirArt) {
  char owner[64]; int profile;
  identityCurrent(owner, sizeof owner, &profile);
  return cat_write_cache_if_identity(dirArt, owner, profile);
}

int cat_read_cache(const char *dirArt) {
  char path_str[600];
  char user[64];
  int profile = 0;
  CacheCab c;
  FILE *f;
  CatItem *new_one;
  CatRow reads_f[CAT_ROW_MAX];
  int nRead = 0;
  pathCache(dirArt, path_str, sizeof path_str);
  f = fopen(path_str, "rb");
  if (!f) return 0;
  if (fread(&c, sizeof c, 1, f) != 1) { fclose(f); return 0; }
  // RECUSA em vez de ler torto. Struct diferente = arquivo de outra build.
  if (c.magic != CACHE_MAGIC ||
      !(c.version == CACHE_VERSION ||
        (c.version == CACHE_VERSION_SO_P1 && c.profile == 1)) ||
      c.sizeItem != sizeof(CatItem) || c.sizeRow != sizeof(CatRow) ||
      c.nItems < 0 || c.nItems > CAT_MAX ||
      c.nRows < 0 || c.nRows > CAT_ROW_MAX) {
    fclose(f);
    printf("[cat] cache discarded (format from another build)\n");
    remove(path_str);
    return 0;
  }
  // CACHE DE OUTRA PESSOA E RECUSADO E APAGADO, nao apenas ignorado.
  //
  // Ignorar deixaria o arquivo em disco, e ele leva os catalogos da conta
  // anterior com a `base` de cada fileira — que no Xperience carrega um JWT
  // dentro do proprio caminho. Um cache que sobra e credencial que sobra.
  //
  // Apagar aqui e a rede de seguranca, nao a porta da frente: o logout deve
  // chamar cat_erase_cache (ver catalog.h). Esta verificacao tambem cobre o
  // caso que o logout nao ve — trocar de PERFIL dentro da mesma conta, que nao
  // passa por sync_forget_user.
  c.user[sizeof c.user - 1] = 0;
  identityCurrent(user, sizeof user, &profile);
  // O IDIOMA ENTRA NA MESMA COMPARACAO, e pelo mesmo motivo dos outros dois:
  // o arquivo carrega texto ja montado para um idioma. Subir a versao invalida
  // os arquivos antigos UMA VEZ; sem esta linha, trocar de idioma depois disso
  // nao invalidaria nada e a home voltaria a dizer "Programa de TV" em ingles.
  if (strcmp(c.user, user) != 0 || c.profile != profile ||
      c.english != settings_lang_english()) {
    fclose(f);
    printf("[cat] cache discarded (was from another user/profile/language)\n");
    fflush(stdout);
    CACHE_FS_LOCK();
    remove(path_str);
    CACHE_FS_FREE();
    CACHE_MARK_DIRTY();
    return 0;
  }
  new_one = malloc(sizeof(CatItem) * (size_t)(c.nItems > 0 ? c.nItems : 1));
  if (!new_one) { fclose(f); return 0; }
  if (fread(new_one, sizeof(CatItem), (size_t)c.nItems, f) != (size_t)c.nItems) {
    free(new_one); fclose(f); remove(path_str); return 0;
  }
  if (c.nRows > 0) {
    if (fread(reads_f, sizeof(CatRow), (size_t)c.nRows, f)
        != (size_t)c.nRows) {
      free(new_one); fclose(f); remove(path_str); return 0;
    }
    nRead = c.nRows;
  }
  fclose(f);
  // Reaproveita o caminho de troca de bloco, que ja e o seguro para o fio de
  // desenho — e o que corta as janelas de fileira pelo tamanho real.
  cat_set_all(new_one, c.nItems, reads_f, nRead);
  cameOfCache = 1;
  free(new_one);
  printf("[cat] cache read: %d titles, %d rows\n", c.nItems, nRead);
  fflush(stdout);
  return 1;
}

int cat_of_cache(void) { return cameOfCache; }

// ASSINATURA DE UM CATALOGO: o que a home DESENHA dele — fileiras (chave,
// titulo, janela) e a identidade de cada item (imdb, tipo). FNV-1a sobre isso.
// Arte, sinopse e contagens nao entram: mudam sem que a home mude de forma.
// Serve para a descoberta saber se o que ela acabou de montar e o MESMO que ja
// esta na tela, e nesse caso nao publicar — publicar igual e remontar a home
// por nada, que e o "ela fica recarregando" do dono.
unsigned long cat_signature_of(const CatItem *list, int count,
                                const CatRow *fl, int nf) {
  unsigned long h = 2166136261UL;
  int i;
  const char *p;
#define MIX(str) for (p = (str); p && *p; p++) { h ^= (unsigned char)*p; h *= 16777619UL; }
  for (i = 0; i < nf; i++) {
    MIX(fl[i].key2); MIX(fl[i].title_text); MIX(fl[i].kind);
    // A URL efetiva faz parte do contrato visual: trocar a origem mantendo o
    // mesmo id deve forcar a nova linha a chegar a Home.
    MIX(fl[i].base); MIX(fl[i].catId);
    h ^= (unsigned long)fl[i].ini * 31UL + (unsigned long)fl[i].n; h *= 16777619UL;
    h ^= (unsigned long)fl[i].state; h *= 16777619UL;
  }
  for (i = 0; i < count; i++) {
    MIX(list[i].imdb); MIX(list[i].kind); MIX(list[i].title_text);
    MIX(list[i].poster); MIX(list[i].backdrop); MIX(list[i].logo);
    MIX(list[i].backdropCatalog); MIX(list[i].backdropTmdb);
    MIX(list[i].backdropTrakt); MIX(list[i].genre_name); MIX(list[i].meta);
    MIX(list[i].age_rating); MIX(list[i].synopsis);
  }
#undef MIX
  return h;
}

unsigned long cat_signature(void) {
  unsigned long h;
  pthread_mutex_lock(&pubLock);
  h = cat_signature_of(items, n, rows_, nRows_);
  pthread_mutex_unlock(&pubLock);
  return h;
}

int cat_n(void) { return __atomic_load_n(&n, __ATOMIC_ACQUIRE); }

// PONTEIRO E CONTAGEM DA MESMA TROCA. A troca publica `n = 0`, o ponteiro e
// `n` novo, nessa ordem — mas o ARM da TV nao garante que outro fio veja as
// escritas na ordem feita sem barreira, e ler o `n` novo (maior) com o ponteiro
// velho indexa alem do fim do bloco velho. Com release/acquire, reler o
// ponteiro depois da contagem e achar o mesmo prova que os dois sao do mesmo
// bloco; se mudou no meio, le de novo.
const CatItem *cat_item(int i) {
  for (;;) {
    CatItem *p = __atomic_load_n(&items, __ATOMIC_ACQUIRE);
    int k = __atomic_load_n(&n, __ATOMIC_ACQUIRE);
    if (!p || k <= 0) return NULL;
    if (__atomic_load_n(&items, __ATOMIC_ACQUIRE) == p)
      return &p[((i % k) + k) % k];
  }
}

// ":<digitos>:<digitos>" e so isso — o sufixo de temporada/episodio.
static int ehSuffixEp(const char *r) {
  int n = 0;
  if (*r != ':') return 0;
  r++;
  while (*r >= '0' && *r <= '9') { r++; n++; }
  if (!n || *r != ':') return 0;
  r++; n = 0;
  while (*r >= '0' && *r <= '9') { r++; n++; }
  return n && !*r;
}

// ERA "compara so ate o primeiro ':'", porque serie com progresso e guardada
// como "tt123:2:1" e quem procura tem so "tt123". O corte cego cobrava caro em
// id que NAO e do IMDb: canal e "cs:channel:<hash>", e o primeiro ':' cai logo
// depois do prefixo de duas letras — todo canal virava "cs", qualquer um
// "achava" o primeiro da lista, e clicar num abria outro (#37, relato apos a
// 1.0.42: "jumps to a different channel"). O mesmo valia para "kitsu:12345".
//
// A regra agora nao adivinha pelo prefixo: ou os dois ids sao iguais, ou o que
// sobra de um lado e EXATAMENTE ":<temporada>:<episodio>". E o unico sufixo que
// este codigo mesmo cria.
static int sameTitle(const char *a, const char *b) {
  size_t in, nb;
  if (!strcmp(a, b)) return 1;
  // O que pode sobrar de um lado e SO ":<temporada>:<episodio>", que e como o
  // progresso de serie e chaveado. Quem procura tem o id do titulo; quem esta
  // guardado pode ter o episodio grudado. Qualquer outra diferenca e outro
  // titulo.
  in = strlen(a); nb = strlen(b);
  { const char *lon = in > nb ? a : b, *cur = in > nb ? b : a;
    size_t nc = in > nb ? nb : in;
    const char *r = lon + nc;
    if (strncmp(lon, cur, nc)) return 0;
    return ehSuffixEp(r); }
}

void cat_dir_recording(const char *dir) {
  if (dir && *dir) snprintf(dirRecording, sizeof dirRecording, "%s", dir);
}

int cat_index_by_imdb(const char *imdb) {
  int i;
  if (!imdb || !imdb[0]) return -1;
  for (i = 0; i < cat_n(); i++) {
    const CatItem *c = cat_item(i);
    if (c && c->imdb[0] && sameTitle(c->imdb, imdb)) return i;
  }
  return -1;
}

static int normalizeIndex(int idx_) {
  int i = cat_n();
  if (i < 1) return -1;
  return ((idx_ % i) + i) % i;
}

void cat_point_episode(int idx_, int season, int episode2) {
  int e;
  idx_ = normalizeIndex(idx_);
  if (idx_ < 0 || !(season > 0 && episode2 > 0)) return;
  if (items[idx_].season != season || items[idx_].episode2 != episode2)
    items[idx_].nameEpisode[0] = 0;
  items[idx_].season = season;
  items[idx_].episode2  = episode2;
  changed();
  for (e = 0; e < cat_n_episodes(idx_); e++) {
    const CatEp *ep = cat_episode(idx_, e);
    if (ep && ep->season == season && ep->episode2 == episode2) {
      snprintf(items[idx_].nameEpisode, sizeof items[idx_].nameEpisode, "%s", ep->name_str);
      break;
    }
  }
}

void cat_apply_progress(int idx_,double pos,double dur,int season,int episode) {
  idx_=normalizeIndex(idx_);if(idx_<0)return;
  ProgLog r={0};r.posSec=pos;r.durSec=dur;r.percent=-1;
  items[idx_].posSec=pos;items[idx_].durationSec=dur;
  items[idx_].progress=(int)(100*prog_fraction(&r));
  items[idx_].remainingMin=dur>pos?(int)((dur-pos)/60+.5):0;
  cat_point_episode(idx_,season,episode);changed();
}

// Reaplica o que esta em progress.c sobre itens[]. Os registros vem do mais
// novo para o mais antigo, e cada titulo recebe so o primeiro que casar: numa
// serie com varios episodios gravados, e o episodio mais recente que a fileira
// e o "Retomar" querem mostrar.
static int applyProgressOfDisk(void) {
  ProgLog *records=calloc(PROG_MAX,sizeof *records);
  if(!records)return 0;
  int total=prog_read(records,PROG_MAX),applied=0;
  for(int j=0;j<cat_n();j++) {
    if(items[j].resumeManaged)continue;
    char id[64];prog_content_id(id,sizeof id,items[j].imdb,NULL,NULL);
    if(!*id)continue;
    int found=0;
    for(int i=0;i<total;i++) {
      if(strcmp(id,records[i].contentId))continue;
      found=1;
      if(items[j].resumedMs>records[i].lastWatchedMs)break;
      cat_apply_progress(j,records[i].posSec,records[i].durSec,records[i].season,records[i].episode2);
      items[j].progress=(int)(100*prog_fraction(&records[i]));
      items[j].resumedMs=records[i].lastWatchedMs;applied++;
      break;
    }
    if(!found&&items[j].resumedMs>0&&!items[j].resumeFollowing) {
      items[j].posSec=items[j].durationSec=0;items[j].progress=items[j].remainingMin=0;items[j].resumedMs=0;changed();
    }
  }
  free(records);return applied;
}
void cat_reapply_progress(void) { applyProgressOfDisk(); }


// TIRA O ITEM DA JANELA DA FILEIRA QUE O CONTEM. Issue #22.
//
// cat_reset_progress, logo abaixo, apaga o que a legenda desenha — mas o card
// CONTINUA na fileira, agora sem barra, ate a proxima remontagem do catalogo.
// Foi o que o relator descreveu depois do conserto das tres fontes: "e removido
// mesmo, mas so some quando eu fecho o app e abro de novo".
//
// COMO, sem quebrar as outras fileiras: as janelas sao disjuntas e contiguas
// (ver CatRow em catalog.h), entao um item pertence a UMA fileira so.
// Encolher `n` e deslocar o resto DENTRO da janela nao move nenhum indice de
// outra fileira — o que sobra e um slot orfao no fim, que fileira nenhuma
// referencia. Compactar o vetor de itens, que seria o reflexo obvio, faria o
// contrario: mudaria o `ini` de todas as fileiras seguintes.
//
// ORDEM DAS DUAS ESCRITAS, e ela importa porque o fio de desenho le sem trava:
// `n` desce PRIMEIRO. Um leitor no meio disso ve a fileira uma unidade menor
// com o conteudo ainda antigo — um quadro com o card repetido no pior caso —,
// nunca um indice fora da janela. Na ordem inversa ele leria o slot orfao.
//
// A REVISAO SOBE AQUI TAMBEM (medido em 22/09, tests/cwremover.sh). A home
// (syncRows) ganhou na 1.4 um guarda curto por contadores: com
// cat_revision, row_revision, col_revision e o numero de fileiras iguais ela sai
// sem olhar as janelas. Esta funcao encolhia `n` sem bumpar nada, entao a home
// seguia com a contagem VELHA: o card tirado era coberto pelo vizinho e o
// ultimo aparecia duas vezes (o slot orfao), e so a proxima republicacao
// acertava a fileira. So quando a fileira esvaziava — nRows_ mudava — a home
// via na hora. E o mesmo contrato de cat_swap_resume, que faz a mesma
// operacao por troca de bloco e sempre bumpou.
//
// AS FAIXAS DE EPISODIO ANDAM JUNTO com os itens: epIni/epCount sao por indice,
// e deslocar so os itens deixava cada titulo apos o tirado com os episodios do
// vizinho na pagina de detalhe.
//
// Chamar com pubLock tomada. `r` e a fileira que contem `indice`.
static void removeDaWindow(int r, int idx_) {
  CatRow *f = &rows_[r];
  int howmany, orphan;
  f->n--;
  howmany = f->ini + f->n - idx_;
  orphan = f->ini + f->n;
  if (howmany > 0) {
    memmove(&items[idx_], &items[idx_ + 1], sizeof(CatItem) * (size_t)howmany);
    if (epIni && epCount && orphan < nTracks) {
      memmove(&epIni[idx_], &epIni[idx_ + 1], sizeof(int) * (size_t)howmany);
      memmove(&epCount[idx_], &epCount[idx_ + 1], sizeof(int) * (size_t)howmany);
    }
  }
  if (epCount && orphan < nTracks) epCount[orphan] = 0;
  // Fileira que esvaziou sai da lista, senao a home desenha um titulo com
  // nada embaixo. Mesmo protocolo: zera a contagem antes de mexer no vetor.
  if (f->n < 1) {
    int k, total = nRows_;
    nRows_ = 0;
    for (k = r; k + 1 < total; k++) rows_[k] = rows_[k + 1];
    nRows_ = total - 1;
  }
  catRevision++; changed();
}

// Devolve 1 se achou e tirou.
int cat_remove_item_da_row(int idx_) {
  int r;
  if (idx_ < 0 || idx_ >= n) return 0;
  pthread_mutex_lock(&pubLock);
  for (r = 0; r < nRows_; r++) {
    CatRow *f = &rows_[r];
    char name_str[sizeof f->key2];
    if (idx_ < f->ini || idx_ >= f->ini + f->n) continue;
    // COPIA O NOME ANTES, porque a compactacao em removeDaWindow sobrescreve
    // fils[r] com a fileira seguinte — ler f->chave depois dela imprime o nome
    // ERRADO. O teste pegou: tirando os tres itens da "retomada", a terceira
    // linha dizia "populares".
    snprintf(name_str, sizeof name_str, "%s", f->key2);
    removeDaWindow(r, idx_);
    printf("[cat] item %d removed from row \"%s\"\n", idx_, name_str);
    fflush(stdout);
    pthread_mutex_unlock(&pubLock);
    return 1;
  }
  pthread_mutex_unlock(&pubLock);
  return 0;
}

// FRACO pelo mesmo motivo de tend_register no topo: os testes leves compilam
// catalog.c sem progress.c. No app progress.c define a de verdade.
__attribute__((weak)) int prog_removed_wins(const char *imdb, long long instantMs) {
  (void)imdb; (void)instantMs; return 0;
}

static int rowResume(void) {
  int r;
  for (r = 0; r < nRows_; r++) if (!strcmp(rows_[r].key2, "continue_watching")) return r;
  return -1;
}

// Tira da janela de "Continuar assistindo" os itens para os quais `quer`
// responde 1. Do fim para o comeco, para o indice seguinte nao andar debaixo
// do laco. pubLock tomada. Devolve quantos saíram.
static int pruneResume(int (*wants)(const CatItem *, const void *), const void *u) {
  int r = rowResume(), i, taken_out = 0;
  if (r < 0) return 0;
  for (i = rows_[r].ini + rows_[r].n - 1; r >= 0 && i >= rows_[r].ini; i--) {
    if (!wants(&items[i], u)) continue;
    { int was = nRows_;
      removeDaWindow(r, i);
      taken_out++;
      if (nRows_ != was) break; }   // esvaziou: a fileira nao existe mais
  }
  return taken_out;
}

static int sameWorkThat(const CatItem *c, const void *u) {
  char a[32], b[32];
  id_base(c->imdb, a, sizeof a);
  id_base((const char *)u, b, sizeof b);
  return a[0] && !strcmp(a, b);
}

// A remocao vence o item: ver prog_removed_wins. resumedMs e o paused_at do
// Trakt/Simkl ou o lastWatched da conta; 0 perde, e a propria funcao consulta o
// registro local para o caso "assistiu de novo aqui".
static int removedWins(const CatItem *c, const void *u) {
  (void)u;
  return c->imdb[0] && prog_removed_wins(c->imdb, c->resumedMs);
}

// "TIRAR DE CONTINUAR ASSISTINDO", NA HORA E POR IDENTIDADE.
//
// Por imdb, e nao pelo indice que a modal guardou: o fio de
// desc_redo_resume troca o bloco (cat_swap_resume) a qualquer
// instante, e um indice de antes da troca tiraria OUTRO titulo. Sob pubLock a
// busca e a remocao enxergam o mesmo bloco. Tira TODOS os cards da mesma obra
// na janela — episodios diferentes da mesma serie sao um card so para quem
// esta olhando.
int cat_remove_resume(const char *imdb) {
  int k;
  if (!imdb || !imdb[0]) return 0;
  pthread_mutex_lock(&pubLock);
  k = pruneResume(sameWorkThat, imdb);
  pthread_mutex_unlock(&pubLock);
  printf("[cat] %s removed from Continue watching: %d card(s)\n", imdb, k);
  fflush(stdout);
  return k;
}

void cat_reset_progress(int idx_) {
  if (idx_ < 0 || idx_ >= n) return;
  // Os quatro campos que a home le para decidir se o card entra em "Continuar
  // assistindo" e o que escrever na legenda dele. Zerar so `progresso` deixaria
  // a linha "T1, E8 · 16 min" desenhada sobre um card sem barra.
  items[idx_].progress   = 0;
  items[idx_].remainingMin = 0;
  items[idx_].season   = 0;
  items[idx_].episode2    = 0;
  changed();
}

void cat_save_progress(int idx_, double posSec, double durSec) {
  cat_save_progress_ep(idx_,posSec,durSec,0,0);
}

void cat_save_progress_ep(int idx_,double pos,double dur,int season,int episode) {
  idx_=normalizeIndex(idx_);if(idx_<0)return;
  const CatItem *item=&items[idx_];ProgLog r={0};r.percent=-1;
  prog_content_id(r.contentId,sizeof r.contentId,item->imdb,NULL,NULL);
  snprintf(r.kind,sizeof r.kind,"%s",item->kind);
  /* Source coordinates are mapped back to this card, for every season card. */
  if(item->imdbSource[0] && item->seasonSource>0 && season==item->seasonSource)season=1;
  r.season=season;r.episode2=episode;r.posSec=pos;r.durSec=dur;
  snprintf(r.title_text,sizeof r.title_text,"%s",item->title_text);
  snprintf(r.nameEpisode,sizeof r.nameEpisode,"%s",item->nameEpisode);
  snprintf(r.poster,sizeof r.poster,"%s",item->poster);snprintf(r.backdrop,sizeof r.backdrop,"%s",item->backdrop);
  snprintf(r.logo,sizeof r.logo,"%s",item->logo);
  if(prog_write_log_local(&r))cat_apply_progress(idx_,pos,dur,season,episode);
}

unsigned cat_revision(void) { return catRevision; }
unsigned cat_revision_items(void) { return __atomic_load_n(&catChanges, __ATOMIC_ACQUIRE); }

int cat_n_episodes(int indexItem) {
  int m = cat_n();
  // epCount so nasce em ensureTracks, que em cat_load vem DEPOIS de
  // aplicar o progresso do disco — e aplicar progresso de serie pergunta
  // pelos episodios. Sem esta guarda o arranque caia com progresso gravado.
  if (m < 1 || !epCount) return 0;
  indexItem = ((indexItem % m) + m) % m;
  return epCount[indexItem];
}

const CatEp *cat_episode(int indexItem, int i) {
  int m = cat_n();
  if (m < 1 || !epCount || !epIni) return NULL;
  indexItem = ((indexItem % m) + m) % m;
  if (i < 0 || i >= epCount[indexItem]) return NULL;
  return &eps[epIni[indexItem] + i];
}

int cat_n_rows(void) { return nRows_; }
const CatRow *cat_row(int r) {
  return (r >= 0 && r < nRows_) ? &rows_[r] : NULL;
}

int cat_copy_row(const char *key2, CatItem *out2, int max,
                       CatRow *meta) {
  int r, count;
  if (!key2 || !*key2 || !out2 || max < 1) return 0;
  pthread_mutex_lock(&pubLock);
  for (r = 0; r < nRows_; r++) {
    CatRow *f = &rows_[r];
    if (strcmp(f->key2, key2) || f->n < 1) continue;
    count = f->n < max ? f->n : max;
    if (f->ini < 0 || f->ini + count > n || !items) break;
    memcpy(out2, items + f->ini, sizeof(CatItem) * (size_t)count);
    if (meta) *meta = *f;
    pthread_mutex_unlock(&pubLock);
    return count;
  }
  pthread_mutex_unlock(&pubLock);
  return 0;
}

// ACRESCENTA UM titulo ao fim do catalogo e devolve o indice dele.
//
// Existe para o titulo que veio de FORA: um credito na filmografia de um ator
// ou um item de "Mais como este" que o catalogo do dono nao tem. Sem isto o
// item ficava apagado e nao abria, o que deixava a filmografia decorativa.
//
// Usa a MESMA troca de bloco de cat_set_all, pelo mesmo motivo (leitor no
// fio de desenho dentro do bloco antigo), com duas diferencas:
//   - acrescenta no FIM, entao as janelas (ini,n) das fileiras continuam
//     valendo e nao precisam ser derrubadas;
//   - `n` NAO e zerado: subir a contagem depois que o bloco novo ja esta
//     publicado e seguro, e zerar faria a home piscar a cada titulo aberto.
void cat_set_in_list(int i, int inList) {
  if (!items || n <= 0 || i < 0 || i >= n) return;
  // SO SOBE A REVISAO SE MUDOU DE FATO: os reconciliadores (saved.c,
  // account_lib.c) remarcam o que ja estava marcado, e uma revisao que sobe sem
  // mudanca faria o painel de Salvos reconstruir a toa.
  if (items[i].inList == (inList ? 1 : 0)) return;
  items[i].inList = inList ? 1 : 0;
  changed();
}

// O MESMO TITULO VIVE EM VARIAS FILEIRAS, cada uma com a sua copia do CatItem
// (a watchlist do Trakt, "Trending", uma colecao). Marcar so a copia do cartao
// segurado deixava as outras dizendo o contrario: salvar pelo Trending nao
// acendia o da watchlist, e remover pelo Trending deixava a copia da watchlist
// marcada — o menu seguinte voltava a oferecer "Remover" para algo ja removido.
int cat_set_in_list_imdb(const char *imdb, int inList) {
  int i, k = 0;
  if (!items || n <= 0 || !imdb || !imdb[0]) return 0;
  for (i = 0; i < n; i++)
    if (!strcmp(items[i].imdb, imdb)) {
      if (items[i].inList != (inList ? 1 : 0)) { items[i].inList = inList ? 1 : 0; changed(); }
      k++;
    }
  return k;
}
int cat_imdb_in_list(const char *imdb) {
  int i;
  if (!items || n <= 0 || !imdb || !imdb[0]) return 0;
  for (i = 0; i < n; i++) if (items[i].inList && !strcmp(items[i].imdb, imdb)) return 1;
  return 0;
}

// Atualiza um espelho de item somente quando o indice ainda pertence ao bloco
// atualmente publicado. A modal pode receber a resposta do worker depois que
// a descoberta trocou o catalogo; nesse caso ignorar e seguro, escrever por um
// indice antigo poderia alterar outro titulo.
void cat_update_item(int i, const CatItem *item) {
  if (!item || !items || n <= 0 || i < 0 || i >= n) return;
  items[i] = *item;
  changed();
}

// Acrescenta N de UMA VEZ. cat_append copia o catalogo inteiro a cada
// chamada, e a busca a chamava POR RESULTADO: com 300 titulos no acervo sao
// ~2,3 MB por copia, vezes 40 resultados, no fio de DESENHO, a cada tecla. Era
// o travamento que aparecia como "a busca engasga quando digito".
//
// Uma troca de bloco so, seguindo a mesma ordem de cat_set: zera `n` antes
// de trocar o ponteiro (o desenho ve catalogo vazio por um quadro em vez de ler
// memoria liberada) e nao libera o bloco velho aqui — um leitor pode estar
// dentro dele; ele morre em cat_frame, depois do quadro em curso.
int cat_append_batch(const CatItem *v, int count, int *outIdx) {
  CatItem *new_one;
  int newN, k;
  if (!v || count < 1 || n < 1) return 0;
  if (n + count > CAT_MAX) count = CAT_MAX - n;
  if (count < 1) return 0;
  newN = n + count;
  new_one = malloc(sizeof(CatItem) * (size_t)newN);
  if (!new_one) return 0;
  pthread_mutex_lock(&pubLock);
  memcpy(new_one, items, sizeof(CatItem) * (size_t)n);
  memcpy(&new_one[n], v, sizeof(CatItem) * (size_t)count);
  { int k; for (k = 0; k < count; k++) {
      if (v[k].poster[0])   art_fallback_register(v[k].poster,   v[k].imdb, 1);
      if (v[k].backdrop[0]) art_fallback_register(v[k].backdrop, v[k].imdb, 0); } }
  if (outIdx) for (k = 0; k < count; k++) outIdx[k] = n + k;
  retire(items);
  __atomic_store_n(&items, new_one, __ATOMIC_RELEASE);
  nAllocated = newN;
  __atomic_store_n(&n, newN, __ATOMIC_RELEASE);
  ensureTracks(nAllocated);
  changed();
  pthread_mutex_unlock(&pubLock);
  return count;
}

// Ver catalog.h. Mesma troca de bloco de cat_append_batch (acrescenta no
// FIM, janelas continuam valendo, `n` nao zera), feita inteira sob pubLock:
// quem chama e o fio da descoberta, e o de "Continuar assistindo" pode estar
// trocando o bloco ao mesmo tempo.
int cat_merge_lists(const CatItem *v, int count) {
  CatItem *new_one;
  int m, k, i, marked = 0, new_ones = 0;
  if (!v || count < 1) return 0;
  pthread_mutex_lock(&pubLock);
  // NADA MUDA, NADA SE COPIA. E o caso comum da volta silenciosa (a mesma
  // lista de cinco minutos atras): cada troca de bloco copia o catalogo
  // inteiro, e o CatItem passa de 15 KB.
  { int missing = 0;
    for (k = 0; k < count && !missing; k++) {
      int found = 0;
      if (!v[k].imdb[0]) continue;
      for (i = 0; i < n && !found; i++)
        if (!strcmp(items[i].imdb, v[k].imdb) &&
            (!v[k].inList || items[i].inList) &&
            (!v[k].inCollection || items[i].inCollection)) found = 1;
      if (!found) missing = 1;
    }
    if (!missing) { pthread_mutex_unlock(&pubLock); return 0; } }
  new_one = malloc(sizeof(CatItem) * (size_t)(n + count > 0 ? n + count : 1));
  if (!new_one) { pthread_mutex_unlock(&pubLock); return 0; }
  if (n > 0) memcpy(new_one, items, sizeof(CatItem) * (size_t)n);
  m = n;
  for (k = 0; k < count; k++) {
    int found = 0;
    if (!v[k].imdb[0]) continue;
    for (i = 0; i < m; i++) {
      if (strcmp(new_one[i].imdb, v[k].imdb)) continue;
      if (v[k].inList)   new_one[i].inList = 1;
      if (v[k].inCollection) new_one[i].inCollection = 1;
      found = 1;
    }
    if (found) { marked++; continue; }
    if (m >= CAT_MAX) continue;
    new_one[m] = v[k];
    if (v[k].poster[0])   art_fallback_register(v[k].poster,   v[k].imdb, 1);
    if (v[k].backdrop[0]) art_fallback_register(v[k].backdrop, v[k].imdb, 0);
    m++; new_ones++;
  }
  retire(items);
  __atomic_store_n(&items, new_one, __ATOMIC_RELEASE);
  nAllocated = m;
  __atomic_store_n(&n, m, __ATOMIC_RELEASE);
  ensureTracks(nAllocated);
  changed();
  pthread_mutex_unlock(&pubLock);
  printf("[cat] Trakt lists on screen: %d marked, %d new\n", marked, new_ones);
  fflush(stdout);
  return new_ones;
}

int cat_append(const CatItem *item) {
  CatItem *new_one;
  int newN;
  if (!item || n < 1) return -1;
  if (n >= CAT_MAX) return -1;
  newN = n + 1;
  new_one = malloc(sizeof(CatItem) * (size_t)newN);
  if (!new_one) return -1;
  pthread_mutex_lock(&pubLock);
  memcpy(new_one, items, sizeof(CatItem) * (size_t)n);
  memcpy(&new_one[n], item, sizeof(CatItem));
  retire(items);
  __atomic_store_n(&items, new_one, __ATOMIC_RELEASE);
  nAllocated = newN;
  __atomic_store_n(&n, newN, __ATOMIC_RELEASE);
  ensureTracks(nAllocated);
  changed();
  if (new_one[newN - 1].poster[0]) art_fallback_register(new_one[newN - 1].poster, new_one[newN - 1].imdb, 1);
  if (new_one[newN - 1].backdrop[0]) art_fallback_register(new_one[newN - 1].backdrop, new_one[newN - 1].imdb, 0);
  pthread_mutex_unlock(&pubLock);
  return newN - 1;
}

void cat_set(const CatItem *list, int count) {
  cat_set_all(list, count, NULL, 0);
}

void cat_republish_rows(const CatRow *newRows, int nNew) {
  int k, q, v = 0;
  if (!newRows || nNew < 1 || n < 1) return;
  q = nNew > CAT_ROW_MAX ? CAT_ROW_MAX : nNew;
  pthread_mutex_lock(&pubLock);
  // A JANELA QUE ESTA PUBLICADA VENCE A DA MONTAGEM, para a mesma chave. Quem
  // chama (desc_rebuild_rows) republica o retrato da ultima montagem
  // completa, e ele nao sabe do que mudou depois SEM REDE: um card tirado de
  // "Continuar assistindo" (cat_remove_resume) ou uma refacao da fileira
  // (cat_swap_resume, que desliza o `ini` das seguintes). Sem isto o
  // proximo sync que remonta as fileiras devolvia n=3 a uma janela que ja era
  // n=2 — o card "voltava" como o primeiro item da fileira de baixo.
  { static CatRow adjust[CAT_ROW_MAX];
    int r;
    for (k = 0; k < q; k++) {
      adjust[k] = newRows[k];
      for (r = 0; r < nRows_; r++)
        if (!strcmp(rows_[r].key2, adjust[k].key2)) {
          adjust[k].ini = rows_[r].ini; adjust[k].n = rows_[r].n; break;
        }
      // Chave que saiu da lista publicada porque ESVAZIOU (o ultimo card de
      // "Continuar assistindo" tirado) nao volta com a janela velha.
      if (r == nRows_ && !strcmp(adjust[k].key2, "continue_watching")) adjust[k].n = 0;
    }
    // E a que NASCEU depois da montagem (cat_swap_resume cria a fileira
    // quando o primeiro titulo entra em progresso) nao some: entra na frente,
    // onde build() e cat_swap_resume a poem.
    { int cw = rowResume(), has = 0;
      for (k = 0; k < q; k++) if (!strcmp(adjust[k].key2, "continue_watching")) has = 1;
      if (cw >= 0 && !has && q < CAT_ROW_MAX) {
        memmove(adjust + 1, adjust, sizeof *adjust * (size_t)q);
        adjust[0] = rows_[cw];
        q++;
      } }
    newRows = adjust; }
  // IGUAL AO QUE ESTA: nao mexe. A remontagem sem rede roda a cada sync e a
  // cada ajuste de fileira; quando o resultado e o mesmo conjunto na mesma
  // ordem, zerar e reescrever as fileiras faz a home se reconstruir por nada.
  if (q == nRows_) {
    int same = 1;
    for (k = 0; k < q && same; k++)
      if (strcmp(newRows[k].key2, rows_[k].key2) ||
          strcmp(newRows[k].base, rows_[k].base) ||
          strcmp(newRows[k].catId, rows_[k].catId) ||
          newRows[k].ini != rows_[k].ini || newRows[k].n != rows_[k].n ||
          newRows[k].state != rows_[k].state) same = 0;
    if (same) { pthread_mutex_unlock(&pubLock); return; }
  }
  nRows_ = 0;                 // ver a nota em catalog.h: zera antes de mexer
  for (k = 0; k < q; k++) {
    CatRow f = newRows[k];
    if (f.ini < 0 || f.ini > n || (f.n < 1 && !f.state)) continue;
    if (f.ini + f.n > n) f.n = n - f.ini;
    rows_[v++] = f;
  }
  nRows_ = v;
  // BUMPA A REVISAO sempre que as fileiras mudaram. cat_set_all e
  // cat_swap_resume ja fazem isto; sem isto aqui, cat_republish_rows
  // (usada por desc_rebuild_rows na mudanca de ordem/colecao/limite sem
  // rede) trocava fils[] sem avisar ninguem — e a home so percebia na proxima
  // publicacao da descoberta. Agora cat_revision() e um guarda correto do
  // estado das fileiras, usado por syncRows em home.c.
  catRevision++; changed();
  pthread_mutex_unlock(&pubLock);
}

void cat_set_all(const CatItem *list, int count,
                      const CatRow *newRows, int nNew) {
  if (count < 0 || count > CAT_MAX || (count > 0 && !list)) return;
  // TROCA DE BLOCO, sem realloc no lugar.
  //
  // cat_set roda no fio da descoberta enquanto o desenho le itens[] no fio
  // principal. Com realloc, o bloco antigo e LIBERADO e o desenho passa a ler
  // memoria morta — foi assim que o app comecou a morrer em home_draw
  // assim que o catalogo cresceu de 40 para 303. Enquanto era vetor estatico o
  // endereco nunca mudava e o problema nao existia.
  //
  // A ordem das tres linhas abaixo e o que torna isto seguro sem trava:
  // zerar `n` primeiro faz o desenho tratar o catalogo como vazio por um
  // quadro (nao desenha nada), e so depois o ponteiro e a contagem sobem. O
  // bloco antigo NAO e liberado aqui: um leitor pode estar dentro dele neste
  // instante. Ele morre em cat_frame, quando o quadro em curso termina (ver
  // aposentar, no topo).
  {
    int newN = count > CAT_MAX ? CAT_MAX : count;
    CatItem *new_one = malloc(sizeof(CatItem) * (size_t)(newN > 0 ? newN : 1));
    if (!new_one) return;
    if (newN > 0) memcpy(new_one, list, sizeof(CatItem) * (size_t)newN);
    // Historico de ORDEM por fileira (trend.h), ANTES da troca e sobre os
    // parametros — le e grava arquivo, e depois da troca `novo` pode ser
    // liberado por uma publicacao seguinte.
    // Arte de host de addon -> imdb, para a reserva de arte (#67).
    { int k; for (k = 0; k < newN; k++) {
        if (new_one[k].poster[0])   art_fallback_register(new_one[k].poster,   new_one[k].imdb, 1);
        if (new_one[k].backdrop[0]) art_fallback_register(new_one[k].backdrop, new_one[k].imdb, 0); } }
    if (newRows) {
      int k;
      for (k = 0; k < nNew && k < CAT_ROW_MAX; k++) {
        CatRow f = newRows[k];
        if (f.ini < 0 || f.ini > newN || (f.n < 1 && !f.state)) continue;
        if (f.ini + f.n > newN) f.n = newN - f.ini;
        if (f.n > 0) tend_register(&f, new_one);
      }
    }
    // As fileiras caem JUNTO com `n`. Elas sao janelas (ini,n) no vetor de
    // itens; deixar as antigas de pe por um quadro enquanto o vetor troca faz o
    // desenho ler fora da faixa.
    pthread_mutex_lock(&pubLock);
    __atomic_store_n(&n, 0, __ATOMIC_RELEASE);
    nRows_ = 0;
    retire(items);
    __atomic_store_n(&items, new_one, __ATOMIC_RELEASE);
    nAllocated = newN;
    __atomic_store_n(&n, newN, __ATOMIC_RELEASE);
    if (newRows && nNew > 0) {
      int k, q = nNew > CAT_ROW_MAX ? CAT_ROW_MAX : nNew;
      int v = 0;
      for (k = 0; k < q; k++) {
        CatRow f = newRows[k];
        // Corta a janela pelo que sobrou de verdade. Um catalogo que respondeu
        // menos itens do que o esperado deixaria a fileira apontando para o
        // vizinho.
        if (f.ini < 0 || f.ini > n || (f.n < 1 && !f.state)) continue;
        if (f.ini + f.n > n) f.n = n - f.ini;
        rows_[v++] = f;
      }
      nRows_ = v;
    }
    // O CICLO COMPLETO TAMBEM NAO TRAZ DE VOLTA. build() chama
    // montarContinuar no comeco e publica aqui dezenas de segundos depois (os
    // manifestos): uma remocao feita nesse meio passaria. Ver a mesma poda em
    // cat_swap_resume. As faixas de episodio que ela desloca sao zeradas
    // logo abaixo de qualquer jeito.
    pruneResume(removedWins, NULL);
    pthread_mutex_unlock(&pubLock);
  }
  // Episodios do catalogo anterior nao valem para o novo: os indices mudaram.
  nEps = 0;
  resetTracks(nAllocated);
  catRevision++; changed();
  (void)0;
  // O progresso e por imdb e vive em progress.c, entao sobrevive a troca —
  // mas precisa ser reaplicado, porque os itens novos nasceram zerados. E aqui
  // que uma linha da conta que antes nao casava com nada passa a casar, quando
  // o titulo dela entra no catalogo.
  applyProgressOfDisk();
}

// TROCA SO A JANELA DE "CONTINUAR ASSISTINDO" (issue #38).
//
// A fileira so era refeita dentro de build(), no ciclo completo da descoberta.
// Fora dele, nada a recompunha: sair do player atualizava o progresso do item
// no lugar (cat_save_progress_ep), mas um titulo que ENTROU em progresso
// nao aparecia na fileira e um que TERMINOU nao saia dela ate o ciclo
// seguinte — o "nao atualiza ou demora" do relato. O progresso da conta, que
// chega pelo sync fora de qualquer ciclo, caia no mesmo vazio.
//
// A cirurgia e uma troca de bloco igual a de cat_set_all: a janela da
// fileira fica sempre em ini=0 (os dois pontos de publicacao a poem la), entao
// o vetor novo e [itens novos][resto do acervo a partir do fim da janela
// velha]. As fileiras seguintes andam `delta` posicoes no `ini` — janelas sao
// disjuntas, entao nenhuma outra muda de conteudo. Fileira esvaziada sai da
// lista; fileira que nao existia entra na posicao 0, onde build() a poria.
//
// Roda sob pubLock: a descoberta pode estar trocando o catalogo neste mesmo
// instante, e duas trocas simultaneas liberariam o mesmo bloco duas vezes.
void cat_swap_resume(const CatItem *list, int count) {
  CatRow fresh_ones[CAT_ROW_MAX];
  CatItem *new_one;
  int r, cw = -1, cwIni = 0, cwN = 0, delta, newN, nv = 0;
  if (count < 0) count = 0;
  pthread_mutex_lock(&pubLock);
  for (r = 0; r < nRows_; r++)
    if (!strcmp(rows_[r].key2, "continue_watching")) {
      cw = r; cwIni = rows_[r].ini; cwN = rows_[r].n; break;
    }
  delta = count - cwN;
  newN = n + delta;
  if (newN > CAT_MAX) { count -= newN - CAT_MAX; delta = count - cwN; newN = CAT_MAX; }
  if (newN < 0) { pthread_mutex_unlock(&pubLock); return; }
  new_one = malloc(sizeof(CatItem) * (size_t)(newN > 0 ? newN : 1));
  if (!new_one) { pthread_mutex_unlock(&pubLock); return; }
  if (cwIni) memcpy(new_one, items, sizeof(CatItem) * (size_t)cwIni);
  if (count) memcpy(new_one + cwIni, list, sizeof(CatItem) * (size_t)count);
  if (n - cwIni - cwN > 0)
    memcpy(new_one + cwIni + count, items + cwIni + cwN,
           sizeof(CatItem) * (size_t)(n - cwIni - cwN));
  for (r = 0; r < nRows_; r++) {
    CatRow f = rows_[r];
    if (r == cw) { f.n = count; }
    else if (f.ini >= cwIni + cwN) f.ini += delta;
    if (f.n < 1 && !f.state) continue;
    fresh_ones[nv++] = f;
  }
  if (cw < 0 && count > 0 && nv < CAT_ROW_MAX) {
    memmove(fresh_ones + 1, fresh_ones, sizeof *fresh_ones * (size_t)nv);
    memset(&fresh_ones[0], 0, sizeof fresh_ones[0]);
    snprintf(fresh_ones[0].key2,  sizeof fresh_ones[0].key2,  "continue_watching");
    snprintf(fresh_ones[0].title_text, sizeof fresh_ones[0].title_text, "Continue Watching");
    snprintf(fresh_ones[0].kind,   sizeof fresh_ones[0].kind,   "movie");
    fresh_ones[0].ini = 0; fresh_ones[0].n = count;
    nv++;
  }
  __atomic_store_n(&n, 0, __ATOMIC_RELEASE);
  nRows_ = 0;
  retire(items);
  __atomic_store_n(&items, new_one, __ATOMIC_RELEASE);
  nAllocated = newN;
  __atomic_store_n(&n, newN, __ATOMIC_RELEASE);
  memcpy(rows_, fresh_ones, sizeof *fresh_ones * (size_t)nv);
  nRows_ = nv;
  // A REFACAO NAO TRAZ DE VOLTA O QUE FOI TIRADO. montarContinuar ja filtra,
  // mas um fio que montou ANTES da remocao e publica DEPOIS dela passaria o
  // item velho; sob a mesma trava de cat_remove_resume, ou a remocao ja
  // marcou (e a poda pega aqui) ou ela vem depois (e tira por imdb).
  { int pruned = pruneResume(removedWins, NULL);
    count -= pruned; }
  pthread_mutex_unlock(&pubLock);
  // Os indices andaram: nenhuma faixa de episodio vale para o item novo.
  nEps = 0;
  resetTracks(nAllocated);
  catRevision++; changed();
  applyProgressOfDisk();
  printf("[cat] continue watching rebuilt: %d item(s)\n", count);
  fflush(stdout);
}

void cat_set_episodes(int indexItem, const CatEp *list, int count) {
  int m = cat_n();
  if (!list || count < 1 || m < 1) return;
  indexItem = ((indexItem % m) + m) % m;
  if (count > CAT_EP_MAX) count = CAT_EP_MAX;
  // Anexa no fim do vetor comum. Trocar de temporada varias vezes acumula, mas
  // o teto de CAT_EP_MAX segura e o custo de compactar nao se paga.
  if (nEps + count > CAT_EP_MAX) {
    nEps = 0;
    // Invalidar os indices antes de reutilizar o armazenamento: senao outra
    // serie passa a exibir os episodios da obra que acabou de ser carregada.
    memset(epCount,0,(size_t)nAllocated*sizeof *epCount);
    memset(epIni,0,(size_t)nAllocated*sizeof *epIni);
  }
  memcpy(&eps[nEps], list, sizeof(CatEp) * (size_t)count);
  epIni[indexItem] = nEps;
  epCount[indexItem] = count;
  nEps += count;
}

// Generos de um item, como uma lista de trechos separados por " · ". O primeiro
// campo e sempre "Filme"/"Programa de TV" e nao conta como genero.
static int sharesGenre(const CatItem *a, const CatItem *b) {
  const char *p = a->genre_name;
  int first = 1;
  while (p && *p) {
    const char *sep = strstr(p, "\xc2\xb7");
    char term[64];
    size_t n;
    if (!sep) break;
    p = sep + 2;
    while (*p == ' ') p++;
    sep = strstr(p, "\xc2\xb7");
    n = sep ? (size_t)(sep - p) : strlen(p);
    while (n && (p[n - 1] == ' ')) n--;
    if (n && n < sizeof term) {
      memcpy(term, p, n);
      term[n] = 0;
      if (strstr(b->genre_name, term)) return 1;
    }
    first = 0;
    if (!sep) break;
  }
  (void)first;
  return 0;
}

int cat_similar(int idx_, int *out2, int max) {
  int m = cat_n(), i, k = 0;
  const CatItem *base;
  if (m < 1 || !out2 || max < 1) return 0;
  idx_ = ((idx_ % m) + m) % m;
  base = &items[idx_];
  for (i = 0; i < m && k < max; i++) {
    if (i == idx_) continue;
    if (base->kind[0] && items[i].kind[0] && strcmp(base->kind, items[i].kind)) continue;
    if (!sharesGenre(base, &items[i])) continue;
    out2[k++] = i;
  }
  // Sem nenhum genero em comum a fileira ficaria vazia; ai vale mais mostrar os
  // vizinhos do mesmo tipo que sumir com a secao.
  for (i = 0; i < m && k < max; i++) {
    int j, already = 0;
    if (i == idx_) continue;
    for (j = 0; j < k; j++) if (out2[j] == i) { already = 1; break; }
    if (already) continue;
    if (base->kind[0] && items[i].kind[0] && strcmp(base->kind, items[i].kind)) continue;
    out2[k++] = i;
  }
  // Nota alta primeiro.
  { int a, b, t;
    for (a = 0; a < k; a++)
      for (b = a + 1; b < k; b++)
        if (items[out2[b]].rating > items[out2[a]].rating) {
          t = out2[a]; out2[a] = out2[b]; out2[b] = t;
        } }
  return k;
}
