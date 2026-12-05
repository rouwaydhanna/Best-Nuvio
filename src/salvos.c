// Local "Salvos" (Saved) list. See the long note in salvos.h — in particular
// why it exists (without Trakt, the "+" saved nothing) and why it is not a
// fourth library surface.
#include "salvos.h"
#include "dados.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define SALVOS_ARQ "salvos.txt"

static SalvoItem *itens;
static int nItens, capItens;

// Garante vaga para `n` itens. Cresce em blocos, dobrando, ate SALVOS_MAX.
static int garantir(int n) {
  SalvoItem *novo;
  int cap;
  if (n <= capItens) return 1;
  if (n > SALVOS_MAX) return 0;
  cap = capItens ? capItens * 2 : 64;
  while (cap < n) cap *= 2;
  if (cap > SALVOS_MAX) cap = SALVOS_MAX;
  novo = (SalvoItem *)realloc(itens, sizeof *itens * (size_t)cap);
  if (!novo) return 0;
  itens = novo;
  capItens = cap;
  return 1;
}
static int carregado;
// Goes up on every change to the list (file read, save, remove, forget). The
// Salvos panel rebuilds by it, and not by count: removing one and saving
// another in the same frame would leave the count the same.
static unsigned revisao;
unsigned salvos_revisao(void) { return revisao; }

// Reconciliation mark, same as contalib.c's: how many items the catalog had and
// WHICH was the last item we touched. An equal count does not prove an equal
// catalog — discovery republishes the same number of titles with other content.
static int  marcaCatN = -1;
static int  marcaIdx  = -1;
static char marcaId[24];

// ":<digits>:<digits>" and nothing else. Copy of ehSufixoEp in catalogo.c:
// linking catalogo.c here would drag discovery and network into
// tests/salvos.sh.
static int sufixoEp(const char *r) {
  int k = 0;
  if (*r != ':') return 0;
  r++;
  while (*r >= '0' && *r <= '9') { r++; k++; }
  if (!k || *r != ':') return 0;
  r++; k = 0;
  while (*r >= '0' && *r <= '9') { r++; k++; }
  return k && !*r;
}

int salvos_mesmo_titulo(const char *a, const char *b) {
  char ka[64], kb[64];
  if (!a || !b || !a[0] || !b[0]) return 0;
  if (!strcmp(a, b)) return 1;
  salvos_id_titulo(a, ka, sizeof ka);
  salvos_id_titulo(b, kb, sizeof kb);
  return !strcmp(ka, kb);
}

void salvos_id_titulo(const char *id, char *out, size_t tam) {
  const char *c;
  size_t k;
  if (!out || tam < 1) return;
  out[0] = 0;
  if (!id) return;
  k = strlen(id);
  // The suffix is the LAST TWO ':' — look for the second-to-last from back to
// front.
  c = strrchr(id, ':');
  if (c && c > id) {
    const char *d = c - 1;
    while (d > id && *d != ':') d--;
    // What is left has to be a title id: "tt..." or "<source>:<id>".
    // "kitsu:12:1" is episode 1 of anime 12, and "kitsu" is no title at all.
    if (*d == ':' && d > id && sufixoEp(d) &&
        (!strncmp(id, "tt", 2) || memchr(id, ':', (size_t)(d - id))))
      k = (size_t)(d - id);
  }
  if (k >= tam) k = tam - 1;
  memcpy(out, id, k);
  out[k] = 0;
}

static int acharLocal(const char *imdb) {
  int i;
  if (!imdb || !imdb[0]) return -1;
  for (i = 0; i < nItens; i++)
    if (salvos_mesmo_titulo(itens[i].id, imdb)) return i;
  return -1;
}

int salvos_n(void) { return nItens; }
const SalvoItem *salvos_item(int i) {
  return (i >= 0 && i < nItens) ? &itens[i] : NULL;
}
int salvos_tem(const char *imdb) { return acharLocal(imdb) >= 0; }

// --- FILE -------------------------------------------------------------------
//
// One line per title, fields separated by TAB. Not JSON on purpose: the app
// already carries a reader (js.c) but it is for NETWORK RESPONSES, and writing
// a generator just for this file would cost more than the whole format. TAB and
// not ";" or "|" because movie titles have both and have no tab.
//
// A field missing on read becomes empty, and the line stays valid: a future
// version that adds a column cannot invalidate the file of someone already
// using the app — that is how ajustes.c protected itself (see the KEY note
// there).

static void gravar(void) {
  // ~800 bytes of fields per item + slack, sized to the list AS IT IS NOW. On the
  // heap and not on the stack: the main thread's stack on webOS does not have
  // hundreds of KB to spare for a temporary buffer.
  size_t cap = (size_t)nItens * 900u + 64u;
  char *buf = (char *)malloc(cap);
  size_t k = 0;
  int i;
  if (!buf) return;
  k += (size_t)snprintf(buf + k, cap - k, "# nuvio salvos v1\n");
  for (i = 0; i < nItens && k + 1 < cap; i++)
    k += (size_t)snprintf(buf + k, cap - k, "%s\t%s\t%lld\t%d\t%s\t%s\t%s\n",
                          itens[i].id, itens[i].tipo, itens[i].quandoS,
                          itens[i].nota, itens[i].meta, itens[i].poster,
                          itens[i].titulo);
  dados_gravar(SALVOS_ARQ, buf);
  free(buf);
}

// Cuts the next field up to the TAB, advances `p` and returns the start. Writes
// NUL at the separator: the buffer is ours and dies at the end of
// salvos_iniciar.
static char *campo(char **p) {
  char *ini = *p, *t;
  if (!ini) return (char *)"";
  t = strchr(ini, '\t');
  if (t) { *t = 0; *p = t + 1; } else { *p = NULL; }
  return ini;
}

void salvos_iniciar(void) {
  char *b, *linha, *prox;
  if (carregado) return;
  carregado = 1;
  nItens = 0;
  b = dados_ler(SALVOS_ARQ);
  if (!b) return;
  for (linha = b; linha && *linha && nItens < SALVOS_MAX; linha = prox) {
    char *p, *id, *tipo, *quando, *nota, *meta, *poster, *titulo;
    char *fim = strchr(linha, '\n');
    prox = fim ? fim + 1 : NULL;
    if (fim) *fim = 0;
    if (linha[0] == '#' || !linha[0]) continue;
    p = linha;
    id     = campo(&p);
    tipo   = campo(&p);
    quando = campo(&p);
    nota   = campo(&p);
    meta   = campo(&p);
    poster = campo(&p);
    // THE TITLE IS THE LAST FIELD ON PURPOSE: it is the only one that may contain
    // anything, and being last it needs no separator after it.
    titulo = p ? p : (char *)"";
    if (strncmp(id, "tt", 2)) continue;   // a line without an IMDb is of no use
    // A FILE WRITTEN BY AN EARLIER VERSION may have the same title twice: saving
    // from the "Continuar assistindo" card stored "tt123:1:2", and the same
    // title saved from the detail view came in again as "tt123". The first (the
    // oldest) stays; the other does not get in, and the next gravar() cleans up.
    if (acharLocal(id) >= 0) continue;
    if (!garantir(nItens + 1)) break;
    { SalvoItem *s = &itens[nItens++];
      memset(s, 0, sizeof *s);
      salvos_id_titulo(id, s->id, sizeof s->id);
      snprintf(s->tipo, sizeof s->tipo, "%s", tipo[0] ? tipo : "movie");
      snprintf(s->meta, sizeof s->meta, "%s", meta);
      snprintf(s->poster, sizeof s->poster, "%s", poster);
      snprintf(s->titulo, sizeof s->titulo, "%s", titulo);
      s->quandoS = atoll(quando);
      s->nota = atoi(nota); }
  }
  free(b);
  revisao++;
  printf("[salvos] %d titulos na lista local\n", nItens);
  fflush(stdout);
}

int salvos_definir(const CatItem *ci, int salvo) {
  int k;
  if (!ci || !ci->imdb[0]) return 0;
  // Load on demand: if someone saves before salvos_iniciar (they should not, but
  // the router has many paths), writing over an unread list would ERASE the
  // whole file. Reading first costs once.
  if (!carregado) salvos_iniciar();
  k = acharLocal(ci->imdb);
  if (salvo) {
    if (k >= 0) return 0;
    // FULL: the OLDEST goes out (the first one, the list is in insertion order) and
    // the new one comes in. Refusing the new one was the defect — the "+" lit up
    // and the title went nowhere.
    if (nItens >= SALVOS_MAX || !garantir(nItens + 1)) {
      if (nItens < 1) return 0;
      printf("[salvos] lista cheia (%d); saiu o mais antigo \"%s\" para "
             "\"%s\" entrar\n", nItens, itens[0].titulo, ci->titulo);
      fflush(stdout);
      memmove(&itens[0], &itens[1], sizeof(SalvoItem) * (size_t)(nItens - 1));
      nItens--;
    }
    { SalvoItem *s = &itens[nItens++];
      memset(s, 0, sizeof *s);
      // THE TITLE'S ID, never the episode's: the "+" on the "Continuar
      // assistindo" card arrives with "tt123:1:2", and stored that way it did not
      // match the account's or the watchlist's "tt123".
      salvos_id_titulo(ci->imdb, s->id, sizeof s->id);
      snprintf(s->tipo, sizeof s->tipo, "%s", ci->tipo[0] ? ci->tipo : "movie");
      snprintf(s->titulo, sizeof s->titulo, "%s", ci->titulo);
      snprintf(s->poster, sizeof s->poster, "%s", ci->poster);
      snprintf(s->meta, sizeof s->meta, "%s", ci->meta);
      s->nota = ci->nota;
      s->quandoS = (long long)time(NULL); }
  } else {
    if (k < 0) return 0;
    // Order preserved on removal: the list is drawn in insertion order and swapping
    // the removed one for the last would reorder the panel under the finger of
    // whoever just pressed OK.
    memmove(&itens[k], &itens[k + 1],
            sizeof(SalvoItem) * (size_t)(nItens - k - 1));
    nItens--;
  }
  revisao++;
  gravar();
  return 1;
}

int salvos_aplicar_catalogo(void) {
  int i, marcados = 0, ultimo = -1;
  if (nItens < 1) return 0;
  // An empty catalog has nowhere to mark. Leaving without touching the mark makes
  // the reconciliation try again as soon as the catalog exists.
  if (cat_n() < 1) return 0;
  for (i = 0; i < nItens; i++) {
    int k = cat_indice_por_imdb(itens[i].id);
    if (k < 0) continue;
    cat_definir_na_lista(k, 1);
    marcados++;
    ultimo = k;
  }
  // DOES NOT ADD TO THE CATALOG, and the difference from
  // contalib_aplicar_catalogo is deliberate. There the account's items MUST get
  // into the catalog, otherwise the Library screen would have nothing to show.
  // Here the Salvos panel draws from its OWN list (title and poster are stored in
  // the file), so inflating the catalog with 300 titles just to mark them would
  // cost memory on this TV without giving anything in return. Whoever is in the
  // catalog stays marked; whoever is not shows up in the panel just the same.
  marcaCatN = cat_n();
  marcaIdx = ultimo;
  marcaId[0] = 0;
  if (ultimo >= 0 && ultimo < cat_n()) {
    const CatItem *c = cat_item(ultimo);
    if (c) snprintf(marcaId, sizeof marcaId, "%s", c->imdb);
  }
  return marcados;
}

void salvos_reconciliar(void) {
  const CatItem *c;
  if (nItens < 1 || cat_n() < 1) return;
  if (cat_n() != marcaCatN) { salvos_aplicar_catalogo(); return; }
  if (marcaIdx < 0 || marcaIdx >= cat_n()) return;
  c = cat_item(marcaIdx);
  if (c && !strcmp(c->imdb, marcaId) && c->naLista) return;
  salvos_aplicar_catalogo();
}

// THE UNION IN ONE PASS OVER THE CATALOG, with a hash table by title id.
//
// The previous version was quadratic and, worse, walked the catalog again for
// each local saved item (melhorCopia) and the already built union for each
// marked copy (uniaoAchar), rereading each one's CatItem. A CatItem is over
// 15 KB: with 2000 in the catalog, each read of `imdb` is a cache and TLB miss
// on the TV's ARM, and the count reached tens of thousands per rebuild of the
// Salvos panel (0.5 ms on the Mac, several ms on the C9). Here each catalog
// item is read ONCE and each id becomes a key once.
//
// THE RESULT IS THE SAME, in the same order, and tests/salvos.sh enforces the
// cases:
//   - local saved: points to the FIRST copy with progress, otherwise the first
//     copy in any row (marked or not);
//   - catalog only: one entry per title, in the order of the first marked copy;
//     another marked copy only takes its place if only IT has progress.
typedef struct { unsigned h; int ent; } UniaoSlot;
static UniaoSlot *tabU;
static unsigned   capTabU;
static unsigned char *progU;   // entry already points to a copy with progress
static int        capProgU;

static unsigned hashTitulo(const char *id, char *chave, size_t tam) {
  const unsigned char *p;
  unsigned h = 2166136261u;
  salvos_id_titulo(id, chave, tam);
  for (p = (const unsigned char *)chave; *p; p++) { h ^= *p; h *= 16777619u; }
  return h ? h : 1u;   // 0 marca vaga livre
}

// Title id of entry `e` of the union, to check for hash collisions.
static const char *idDaEntrada(const SalvosEntrada *out, int e) {
  const CatItem *c;
  if (out[e].local >= 0) return itens[out[e].local].id;
  c = cat_item(out[e].cat);
  return c ? c->imdb : "";
}

// Entry with the same key, or -1; `*vaga` receives where to insert.
static int tabAchar(const SalvosEntrada *out, unsigned h, const char *chave,
                    unsigned *vaga) {
  unsigned m = capTabU - 1, i = h & m;
  while (tabU[i].h) {
    if (tabU[i].h == h) {
      char k2[64];
      salvos_id_titulo(idDaEntrada(out, tabU[i].ent), k2, sizeof k2);
      if (!strcmp(k2, chave)) return tabU[i].ent;
    }
    i = (i + 1) & m;
  }
  *vaga = i;
  return -1;
}

int salvos_uniao(SalvosEntrada *out, int cap) {
  int i, k = 0, n = cat_n();
  unsigned precisa = 16;
  char chave[64];
  if (!out || cap < 1) return 0;
  // A table with at least twice the slots of possible entries: linear probing
  // stays short. It grows and stays (main thread only).
  while (precisa < (unsigned)(nItens + n) * 2u) precisa <<= 1;
  if (precisa > capTabU) {
    UniaoSlot *t = (UniaoSlot *)realloc(tabU, sizeof *tabU * precisa);
    if (!t) return 0;
    tabU = t; capTabU = precisa;
  }
  if (cap > capProgU) {
    unsigned char *pp = (unsigned char *)realloc(progU, (size_t)cap);
    if (!pp) return 0;
    progU = pp; capProgU = cap;
  }
  memset(tabU, 0, sizeof *tabU * capTabU);

  for (i = 0; i < nItens && k < cap; i++) {
    unsigned vaga, h = hashTitulo(itens[i].id, chave, sizeof chave);
    // An old file may have the same title twice; acharLocal finds the first, and
    // the first is the one that answers for the title.
    if (tabAchar(out, h, chave, &vaga) >= 0) {
      out[k].local = i; out[k].cat = -1; progU[k] = 0; k++;
      continue;
    }
    out[k].local = i; out[k].cat = -1; progU[k] = 0;
    tabU[vaga].h = h; tabU[vaga].ent = k;
    k++;
  }

  for (i = 0; i < n; i++) {
    const CatItem *c = cat_item(i);
    unsigned vaga, h;
    int j;
    if (!c || !c->imdb[0]) continue;
    h = hashTitulo(c->imdb, chave, sizeof chave);
    j = tabAchar(out, h, chave, &vaga);
    if (j >= 0) {
      if (out[j].local >= 0) {
        // Copy of a local saved item, marked or not: the first with progress,
        // otherwise the first.
        if (out[j].cat < 0) { out[j].cat = i; progU[j] = c->progresso > 0; }
        else if (!progU[j] && c->progresso > 0) { out[j].cat = i; progU[j] = 1; }
      } else if (c->naLista && c->progresso > 0 && !progU[j]) {
        // Second marked copy of the same title: does not become a row. If only IT
        // has the progress, it becomes the copy of the row that already exists.
        out[j].cat = i; progU[j] = 1;
      }
      continue;
    }
    if (!c->naLista || k >= cap) continue;
    out[k].local = -1; out[k].cat = i; progU[k] = c->progresso > 0;
    tabU[vaga].h = h; tabU[vaga].ent = k;
    k++;
  }
  return k;
}

void salvos_esquecer(void) {
  free(itens);
  itens = NULL;
  capItens = 0;
  nItens = 0;
  marcaCatN = marcaIdx = -1;
  marcaId[0] = 0;
  revisao++;
  dados_apagar(SALVOS_ARQ);
  // The file was deleted: reading again gives empty, and lets salvos_iniciar
  // count for the next user instead of getting stuck on "already loaded".
  carregado = 0;
}
