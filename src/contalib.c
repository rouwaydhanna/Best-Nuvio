#include "contalib.h"
#include "vistoep.h"
#include "catalogo.h"
#include "js.h"
#include "idioma.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// It is not in catalogo.h — ctxmenu.c and trakt.c already declare it like this. Repeating the
// declaration instead of touching the header keeps the change inside the files
// of this fix; its right place is catalogo.h, and that is in the report.
extern void cat_historico_definir_id(const char *imdb, const char *tipo, int visto);

static ContaLibItem *itens;
static int nItens;
static ContaVisto *vistos;
static int nVistos;
static int temConta;

// Reconciliation mark. `marcaCatN` starts at -1 on purpose: a catalog with
// zero items is a real state (startup without cache), and -1 ensures that the first
// check against the already-published catalog is not mistaken for "equal".
static int aplicado, marcaIdx = -1, marcaCatN = -1;
static char marcaId[24];

// ---------------------------------------------------------------- leitura

static const char *tipoBase(const char *t) {
  if (t && (!strcmp(t, "series") || !strcmp(t, "show") || !strcmp(t, "tv")))
    return "series";
  return "movie";
}

static int contarLinhas(const char *json) {
  const char *p;
  int k = 0;
  for (p = js_raiz_array(json); p; p = js_prox(js_fim(p))) k++;
  return k;
}

// `added_at` arrives in both forms. The web does `Number(row.added_at)` and falls back to
// Date.now() when it is not finite, i.e. it expects a NUMBER; but the same column
// comes out of Postgres as an ISO timestamp in several RPCs of this server (the
// progress's `watched_at` and `updated_at` already forced js_ms_iso to exist).
// Reading both costs one comparison and avoids a silently scrambled order.
static long long instante(const char *ini, const char *fim, const char *chave) {
  char t[48];
  double d;
  if (js_texto(ini, fim, chave, t, sizeof t)) {
    // QUOTED VALUE, and the order of these two tests matters. js_num skips the
    // opening quote and calls atof, so for "2026-09-01T10:00:00+00:00" it
    // returns 2026 — an instant in 1970 disguised as success, which would come out as
    // a scrambled order and no error. Asking first whether the value is
    // text, and only then what it looks like, is what separates the two cases.
    if (strchr(t, '-') || strchr(t, 'T') || strchr(t, ' ')) return js_ms_iso(t);
    d = atof(t);
  } else {
    d = js_num(ini, fim, chave, 0.0);
  }
  if (d <= 0.0) return 0;
  // Less than 1e12 is SECONDS, not milliseconds — the same rule syncprog.c
  // applies to `last_watched`, and for the same reason: 1e12 ms is September 2001,
  // so any value below that only makes sense in seconds.
  return (long long)(d < 1e12 ? d * 1000.0 : d);
}

// "Filme · Drama · Crime". The genres are NOT translated here: desc_genero_pt
// lives in descoberta.c, and depending on it would drag the whole discovery
// into this module and its test. Whoever draws the line (the detail) already receives
// ready-made text from several English sources.
static void comporGenero(char *dst, size_t tam, const char *tipo,
                         const char *ini, const char *fim) {
  char cru[600];
  const char *p;
  int k;
  // GOES THROUGH i18n() LIKE EVERY TYPE LABEL. This field goes straight to the
  // screen (CatItem.genero, the "Programa de TV · Drama" line), and the translation that
  // exists in catalogo.c only runs on the PACKAGE catalog, when reading extra.txt
  // — an item coming from the ACCOUNT does not go through there. With the app in English the line came out
  // "TV Show" for the package's titles and "Programa de TV" for the account's, on the same
  // home. It is the half of #23 that the 1.0.28 fix did not reach.
  k = snprintf(dst, tam, "%s",
               i18n(strcmp(tipo, "series") ? "Filme" : "Programa de TV"));
  if (k < 0 || (size_t)k + 1 >= tam) return;
  if (!js_bruto(ini, fim, "genres", cru, sizeof cru)) return;
  for (p = cru; *p;) {
    const char *a;
    int q;
    while (*p && *p != '"') p++;
    if (!*p) break;
    a = ++p;
    while (*p && *p != '"') { if (*p == '\\' && p[1]) p++; p++; }
    if (p > a) {
      q = snprintf(dst + k, tam - (size_t)k, " · %.*s", (int)(p - a), a);
      if (q < 0 || (size_t)(k + q) + 1 >= tam) { dst[tam - 1] = 0; return; }
      k += q;
    }
    if (*p) p++;
  }
}

// Where line `v` goes in a vector that already has `k` of `cap` slots: -2 when the
// title is already there and the stored copy is as new as it is; the index of the slot
// to overwrite when the title repeats (a page that overlaps the previous one) or
// when the vector is full and `v` is newer than the OLDEST stored; -1
// when there is no room for it.
//
// THE OLD ONE LEAVES, NEVER THE NEW. It was the defect in Owlphibia29's issue ("the counter
// never went past 205; what I just added does not show up"): the cap
// cut the response in the ORDER THE SERVER ANSWERS, which is no contract
// at all, and the newly saved title was precisely what got left out.
static int vagaPara(const ContaLibItem *novo, int k, int cap,
                    const ContaLibItem *v) {
  int i, velho = -1;
  for (i = 0; i < k; i++)
    if (!strcmp(novo[i].id, v->id))
      return novo[i].addedMs >= v->addedMs ? -2 : i;
  if (k < cap) return k;
  for (i = 0; i < k; i++)
    if (velho < 0 || novo[i].addedMs < novo[velho].addedMs) velho = i;
  return (velho >= 0 && v->addedMs > novo[velho].addedMs) ? velho : -1;
}

int contalib_ler_biblioteca(const char *json) {
  ContaLibItem *novo;
  ContaLibItem linha;
  const char *p;
  int *seq;
  int total, cap, k = 0, lidas = 0, fora = 0, i, j;

  total = contarLinhas(json);
  // RULE 1 OF SECTION 1.6, and it is the reason this function returns -1 instead
  // of 0. An empty response with a stored list replaces NOTHING: it may be the wrong profile,
  // a mishandled 401 or the server being down, and swapping a good list
  // for nothing is the only failure in this area that the person cannot undo.
  if (total < 1) return nItens > 0 ? -1 : 0;
  // READS ALL THE LINES and keeps the most recent CONTALIB_MAX. The vector has
  // the size of the cap, not of the response: memory stays bounded by
  // CONTALIB_MAX, and the whole response is already in the body that sync.c downloaded
  // (bounded by CONTALIB_PAGINAS pages).
  cap = total > CONTALIB_MAX ? CONTALIB_MAX : total;
  novo = (ContaLibItem *)calloc((size_t)cap, sizeof *novo);
  seq = (int *)calloc((size_t)cap, sizeof *seq);
  if (!novo || !seq) { free(novo); free(seq); return -1; }

  for (p = js_raiz_array(json); p; p = js_prox(js_fim(p))) {
    const char *f = js_fim(p);
    ContaLibItem *d = &linha;
    char t[24];
    int vaga;
    // ZEROES THE ROW on every iteration. The next row must not inherit the fields
    // that it does not bring itself — the real case is a poster: a row without content_id with
    // a poster, the next row with content_id and no poster, and the title showed up
    // with the neighbor's art.
    memset(d, 0, sizeof *d);
    if (!js_texto(p, f, "content_id", d->id, sizeof d->id)) continue;
    snprintf(d->tipo, sizeof d->tipo, "%s",
             tipoBase(js_texto(p, f, "content_type", t, sizeof t) ? t : NULL));
    if (!js_texto(p, f, "name", d->titulo, sizeof d->titulo))
      js_texto(p, f, "title", d->titulo, sizeof d->titulo);
    js_texto(p, f, "poster", d->poster, sizeof d->poster);
    js_texto(p, f, "background", d->backdrop, sizeof d->backdrop);
    js_texto(p, f, "release_info", d->meta, sizeof d->meta);
    comporGenero(d->genero, sizeof d->genero, d->tipo, p, f);
    // imdb_rating comes 0..10 (and sometimes as a string; js_num accepts both).
    // CatItem.nota is a percentage, which is what the detail's badge draws.
    d->nota = (int)(js_num(p, f, "imdb_rating", 0.0) * 10.0 + 0.5);
    if (d->nota < 0 || d->nota > 100) d->nota = 0;
    d->addedMs = instante(p, f, "added_at");
    // `poster_shape` and `addon_base_url` are READ by the web and have nowhere to
    // live here: the library grid is a fixed 2:3 (NV_BIB_POSTER_H) and the
    // detail asks all installed addons for sources, not just one.
    // Recorded so the next person does not think they were forgotten.
    lidas++;
    vaga = vagaPara(novo, k, cap, d);
    if (vaga == -2) continue;                 // repeated, and the stored one stands
    if (vaga == -1) { fora++; continue; }     // older than all the stored ones
    if (vaga < k && strcmp(novo[vaga].id, d->id)) fora++;   // desalojou a mais velha
    novo[vaga] = *d;
    seq[vaga] = lidas;
    if (vaga == k) k++;
  }
  if (k < 1) { free(novo); free(seq); return nItens > 0 ? -1 : 0; }
  if (fora > 0)
    printf("[contalib] biblioteca da conta tem %d itens; guardando os %d mais "
           "recentes (teto %d)\n", k + fora, k, CONTALIB_MAX);

  // Order by `added_at` descending. The library's "Sort" selector has
  // "List order" as the default, and without this that order would be whatever the server
  // decided to return — which is no contract at all. A tie (both without
  // `added_at`) stays in the order the rows arrived.
  //
  // SORTS INDICES, not the items. With the cap at 500 an insertion over the vector
  // of items would move up to ~90 MB of struct per sync cycle on this TV; over
  // integers it is ~60 thousand swaps of 4 bytes, and the items are copied only once.
  {
    int *ord = (int *)malloc(sizeof(int) * (size_t)k);
    ContaLibItem *ordenado = (ContaLibItem *)malloc(sizeof *ordenado * (size_t)k);
    if (ord && ordenado) {
      for (i = 0; i < k; i++) ord[i] = i;
      for (i = 1; i < k; i++) {
        int v = ord[i];
        for (j = i - 1; j >= 0 && (novo[ord[j]].addedMs < novo[v].addedMs
                                   || (novo[ord[j]].addedMs == novo[v].addedMs
                                       && seq[ord[j]] > seq[v])); j--)
          ord[j + 1] = ord[j];
        ord[j + 1] = v;
      }
      for (i = 0; i < k; i++) ordenado[i] = novo[ord[i]];
      free(novo);
      novo = ordenado;
      ordenado = NULL;
    }
    free(ord);
    free(ordenado);
  }
  free(seq);

  free(itens);
  itens = novo;
  nItens = k;
  temConta = 1;
  // Forces a fresh application: the list changed, and the old mark speaks of the catalog
  // as it was for the previous list.
  aplicado = 1;
  marcaCatN = -1;
  marcaIdx = -1;
  printf("[contalib] biblioteca da conta: %d itens\n", k);
  return k;
}

int contalib_ler_vistos(const char *json) {
  ContaVisto *novo;
  const char *p;
  int total, k = 0;

  total = contarLinhas(json);
  if (total < 1) return nVistos > 0 ? -1 : 0;
  if (total > CONTALIB_VISTO_MAX) total = CONTALIB_VISTO_MAX;
  novo = (ContaVisto *)calloc((size_t)total, sizeof *novo);
  if (!novo) return -1;

  for (p = js_raiz_array(json); p && k < total; p = js_prox(js_fim(p))) {
    const char *f = js_fim(p);
    ContaVisto *d = &novo[k];
    char t[24];
    memset(d, 0, sizeof *d);   // same reason as the library read
    if (!js_texto(p, f, "content_id", d->id, sizeof d->id)) continue;
    snprintf(d->tipo, sizeof d->tipo, "%s",
             tipoBase(js_texto(p, f, "content_type", t, sizeof t) ? t : NULL));
    d->temporada = (int)js_num(p, f, "season", 0.0);
    d->episodio  = (int)js_num(p, f, "episode", 0.0);
    d->vistoMs   = instante(p, f, "watched_at");
    k++;
  }
  if (k < 1) { free(novo); return nVistos > 0 ? -1 : 0; }
  free(vistos);
  vistos = novo;
  nVistos = k;
  printf("[contalib] vistos da conta: %d linhas\n", k);
  return k;
}

int contalib_n(void) { return nItens; }
const ContaLibItem *contalib_item(int i) {
  return (i >= 0 && i < nItens) ? &itens[i] : NULL;
}
int contalib_n_vistos(void) { return nVistos; }
const ContaVisto *contalib_visto(int i) {
  return (i >= 0 && i < nVistos) ? &vistos[i] : NULL;
}
int contalib_tem_conta(void) { return temConta && nItens > 0; }

// ---------------------------------------------------------------- catalogo

static void montarItem(CatItem *d, const ContaLibItem *s) {
  memset(d, 0, sizeof *d);
  // CatItem.imdb has 64 since #37 (a channel id is long); ContaLibItem.id
  // has 24, so it fits whole and the `%.15s` that cut here is gone.
  snprintf(d->imdb, sizeof d->imdb, "%s", s->id);
  snprintf(d->tipo, sizeof d->tipo, "%.7s", s->tipo);
  snprintf(d->titulo, sizeof d->titulo, "%s", s->titulo);
  snprintf(d->genero, sizeof d->genero, "%s", s->genero);
  snprintf(d->meta, sizeof d->meta, "%s", s->meta);
  d->nota = s->nota;
  d->naLista = 1;
  if (s->poster[0]) snprintf(d->poster, sizeof d->poster, "%s", s->poster);
  if (s->backdrop[0]) snprintf(d->backdrop, sizeof d->backdrop, "%s", s->backdrop);
  snprintf(d->backdropCatalogo, sizeof d->backdropCatalogo, "%s", d->backdrop);
  if (strstr(d->backdrop, "image.tmdb.org/t/p/"))
    snprintf(d->backdropTmdb, sizeof d->backdropTmdb, "%s", d->backdrop);
  // Fallback art by IMDb id, the same way trakt_lista does it — and
  // for the same reason, with the same size: "medium" and not "small", because
  // metahub serves poster/small as WEBP and THIS TV's libSDL2_image does not load
  // libwebp. With "small" the card never decodes and the cache does not store the failure,
  // so every frame tries again.
  //
  // Only for an IMDb id: the account may store an addon item with its own id
  // (kitsu, anime), and metahub does not answer for those — building the URL like this
  // would give a 404 per frame instead of a card without art.
  if (!strncmp(s->id, "tt", 2)) {
    if (!d->poster[0])
      snprintf(d->poster, sizeof d->poster,
               "https://images.metahub.space/poster/medium/%.15s/img", s->id);
    if (!d->backdrop[0])
      snprintf(d->backdrop, sizeof d->backdrop,
               "https://images.metahub.space/background/medium/%.15s/img", s->id);
    snprintf(d->logo, sizeof d->logo,
             "https://images.metahub.space/logo/medium/%.15s/img", s->id);
  }
}

int contalib_aplicar_catalogo(void) {
  char faltam[CONTALIB_MAX];
  int i, marcados = 0, nFaltam = 0, ultimo = -1;

  if (nItens < 1) return 0;
  // An empty catalog does not accept additions (cat_acrescentar_lote refuses with n<1) and
  // has nowhere to mark. Leaving here, without touching the mark, makes the reconciliation
  // try again as soon as the catalog exists.
  if (cat_n() < 1) return 0;

  memset(faltam, 0, sizeof faltam);
  for (i = 0; i < nItens && i < CONTALIB_MAX; i++) {
    int k = cat_indice_por_imdb(itens[i].id);
    if (k >= 0) { cat_definir_na_lista(k, 1); marcados++; ultimo = k; }
    else { faltam[i] = 1; nFaltam++; }
  }

  if (nFaltam > 0) {
    CatItem *novos = (CatItem *)malloc(sizeof(CatItem) * (size_t)nFaltam);
    int *idx = (int *)malloc(sizeof(int) * (size_t)nFaltam);
    if (novos && idx) {
      int q = 0, entraram;
      for (i = 0; i < nItens && i < CONTALIB_MAX; i++)
        if (faltam[i]) montarItem(&novos[q++], &itens[i]);
      entraram = cat_acrescentar_lote(novos, q, idx);
      if (entraram > 0) { marcados += entraram; ultimo = idx[entraram - 1]; }
      if (entraram < q)
        printf("[contalib] %d itens da conta nao couberam no catalogo\n",
               q - entraram);
    }
    free(novos);
    free(idx);
  }

  aplicado = 1;
  marcaCatN = cat_n();
  marcaIdx = ultimo;
  marcaId[0] = 0;
  if (ultimo >= 0 && ultimo < cat_n()) {
    const CatItem *c = cat_item(ultimo);
    if (c) snprintf(marcaId, sizeof marcaId, "%s", c->imdb);
  }
  printf("[contalib] biblioteca da conta aplicada: %d no catalogo (%d novos)\n",
         marcados, nFaltam);
  return marcados;
}

void contalib_reconciliar(void) {
  const CatItem *c;
  if (!aplicado || nItens < 1) return;
  if (cat_n() < 1) return;
  if (cat_n() != marcaCatN) { contalib_aplicar_catalogo(); return; }
  // An equal count does not prove an equal catalog: discovery may republish the
  // same number of titles with other content. The mark is the LAST item that
  // this function touched — the one that stops matching fastest after a swap, because
  // the appended ones sit at the end of the vector.
  if (marcaIdx < 0 || marcaIdx >= cat_n()) return;
  c = cat_item(marcaIdx);
  if (c && !strcmp(c->imdb, marcaId) && c->naLista) return;
  contalib_aplicar_catalogo();
}

int contalib_aplicar_vistos(void) {
  int i, k = 0, ke = 0;
  for (i = 0; i < nVistos; i++) {
    if (!vistos[i].id[0]) continue;
    // AN EPISODE ROW GOES TO THE EPISODE MAP, and not to the title
    // history. `season` and `episode` always came in this response
    // (PLANO-CONTA-SYNC.md section 1.5) and were read and discarded here: the
    // `continue` below skipped the whole row. That is why the app never
    // knew which episodes the person had watched, only which SERIES.
    if (vistos[i].temporada > 0 || vistos[i].episodio > 0) {
      vistoep_definir(vistos[i].id, vistos[i].temporada, vistos[i].episodio, 1);
      ke++;
      continue;
    }
    cat_historico_definir_id(vistos[i].id, vistos[i].tipo, 1);
    k++;
  }
  if (k) printf("[contalib] %d titulos marcados como vistos pela conta\n", k);
  if (ke) printf("[contalib] %d episodios vistos vindos da conta\n", ke);
  return k;
}

void contalib_esquecer(void) {
  free(itens);
  itens = NULL;
  nItens = 0;
  free(vistos);
  vistos = NULL;
  nVistos = 0;
  temConta = 0;
  aplicado = 0;
  marcaIdx = -1;
  marcaCatN = -1;
  marcaId[0] = 0;
}
