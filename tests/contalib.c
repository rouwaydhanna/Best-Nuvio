// Do the account's library and watched items reach the catalog?
//
// THIS TEST EXISTS BECAUSE THE DEFECT WAS SILENT. `puxarSoLeitura` in sync.c
// called `sync_pull_library` and `sync_pull_watched_items`, counted the rows and
// freed the body. There was no error, no failure log: the account answered, the
// settings summary said "12 in the list" and the Library screen stayed empty
// with the "LOCAL" badge. It was @Haylefal's issue on LG webOS 4.
//
// DOES NOT NEED NETWORK. The bodies below are transcribed from the contract in
// section 1.5 of PLANO-CONTA-SYNC.md, checked against the web app
// (NuvioWeb-0.3.38-beta, js/core/profile/savedLibrarySyncService.js and
// watchedItemsSyncService.js) — including the variations the server produces
// in real life: empty `poster`, null `background`, `imdb_rating` as a string,
// `added_at` sometimes a number in ms, sometimes an ISO timestamp.
//
// The catalog here is a double: contalib.c only needs six functions from it,
// and linking catalogo.c would bring discovery, network and SDL along.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "contalib.h"
#include "catalogo.h"

static int falhas;

static void confere(const char *o_que, int obtido, int esperado) {
  int ok = obtido == esperado;
  printf("  %-58s %s (obtido %d, esperado %d)\n", o_que, ok ? "ok    " : "FALHOU",
         obtido, esperado);
  if (!ok) falhas++;
}

static void confereTexto(const char *o_que, const char *obtido, const char *esperado) {
  int ok = obtido && !strcmp(obtido, esperado);
  printf("  %-58s %s (obtido \"%s\", esperado \"%s\")\n", o_que,
         ok ? "ok    " : "FALHOU", obtido ? obtido : "(nulo)", esperado);
  if (!ok) falhas++;
}

// ---------------------------------------------------------------- dubl do catalogo

#define FALSO_MAX 32
static CatItem cat[FALSO_MAX];
static int catN;

// i18n() RETURNING THE KEY, on purpose: this test checks the PORTUGUESE that
// contalib composes ("Programa de TV · Drama"), and a double that translated
// would change what is being verified. What the double proves, together with
// the code, is that the composition GOES THROUGH translation — if someone
// removes the call, the app goes back to mixing languages on the home (#23) and
// this file doesn't even blink. That's why the assertion that matters is in
// i18n.sh, which sweeps the keys; here it only must not break the link.
const char *i18n(const char *s) { return s; }

int cat_n(void) { return catN; }

const CatItem *cat_item(int i) {
  // The real one wraps the index (`itens[((i % n) + n) % n]`) instead of
  // returning NULL. Copied on purpose: contalib_reconciliar depends on this
  // behavior to check the mark without overrunning the vector.
  if (catN < 1) return 0;
  return &cat[((i % catN) + catN) % catN];
}

static int mesmoTitulo(const char *a, const char *b) {
  while (*a && *b && *a != ':' && *b != ':') { if (*a != *b) return 0; a++; b++; }
  return (!*a || *a == ':') && (!*b || *b == ':');
}

int cat_indice_por_imdb(const char *imdb) {
  int i;
  if (!imdb || !imdb[0]) return -1;
  for (i = 0; i < catN; i++)
    if (cat[i].imdb[0] && mesmoTitulo(cat[i].imdb, imdb)) return i;
  return -1;
}

void cat_definir_na_lista(int i, int naLista) {
  if (i >= 0 && i < catN) cat[i].naLista = naLista ? 1 : 0;
}

int cat_acrescentar_lote(const CatItem *v, int qtd, int *saidaIdx) {
  int k;
  // The real one REFUSES with an empty catalog (`if (!v || qtd < 1 || n < 1)`),
  // and that refusal is the case the reconciliation has to survive: on a
  // startup with no cache, sync finishes before any catalog exists.
  if (!v || qtd < 1 || catN < 1) return 0;
  if (catN + qtd > FALSO_MAX) qtd = FALSO_MAX - catN;
  for (k = 0; k < qtd; k++) {
    cat[catN] = v[k];
    if (saidaIdx) saidaIdx[k] = catN;
    catN++;
  }
  return qtd;
}

static char histId[16][24];
static char histTipo[16][8];
static int  nHist;

void cat_historico_definir_id(const char *imdb, const char *tipo, int visto) {
  if (!visto || nHist >= 16) return;
  snprintf(histId[nHist], sizeof histId[nHist], "%s", imdb ? imdb : "");
  snprintf(histTipo[nHist], sizeof histTipo[nHist], "%s", tipo ? tipo : "");
  nHist++;
}

static int histTem(const char *imdb) {
  int i;
  for (i = 0; i < nHist; i++) if (!strcmp(histId[i], imdb)) return 1;
  return 0;
}

// Seeds the catalog as discovery would: titles that came from the addons.
static void semear(const char *const *ids, int n) {
  int i;
  memset(cat, 0, sizeof cat);
  catN = 0;
  for (i = 0; i < n && i < FALSO_MAX; i++) {
    snprintf(cat[catN].imdb, sizeof cat[catN].imdb, "%s", ids[i]);
    snprintf(cat[catN].titulo, sizeof cat[catN].titulo, "titulo %s", ids[i]);
    snprintf(cat[catN].poster, sizeof cat[catN].poster, "https://addon/%s.jpg", ids[i]);
    catN++;
  }
}

static int naListaDe(const char *imdb) {
  int i = cat_indice_por_imdb(imdb);
  return i >= 0 ? cat[i].naLista : -1;
}

// EVERY item read goes through these two. A regression test has to FAIL against
// the old code, and there contalib_item returns NULL and cat_indice_por_imdb
// returns -1 all the time: dereferencing that kills the process with signal 11,
// and a test that dies doesn't say which contract broke.
static const ContaLibItem ITEM_VAZIO;
static const CatItem CAT_VAZIO;

static const ContaLibItem *item(int i) {
  const ContaLibItem *c = contalib_item(i);
  return c ? c : &ITEM_VAZIO;
}
static const CatItem *catDe(const char *imdb) {
  int i = cat_indice_por_imdb(imdb);
  return i >= 0 ? &cat[i] : &CAT_VAZIO;
}

// ---------------------------------------------------------------- corpos

// Three items, in the shape of section 1.5. The variations are on purpose:
//   - Shawshank is already in the catalog (discovery brought it) -> only gets the mark
//   - Breaking Bad has empty poster and null background          -> fallback art
//   - Inception has ISO added_at and empty genres                 -> other date path
static const char *BIB =
  "[{\"content_id\":\"tt0111161\",\"content_type\":\"movie\","
    "\"name\":\"The Shawshank Redemption\",\"poster\":\"https://art/sr.jpg\","
    "\"poster_shape\":\"POSTER\",\"background\":\"https://art/sr-bg.jpg\","
    "\"description\":\"Dois homens presos.\",\"release_info\":\"1994\","
    "\"imdb_rating\":9.3,\"genres\":[\"Drama\",\"Crime\"],"
    "\"addon_base_url\":\"https://v3-cinemeta.strem.io\","
    "\"added_at\":1756000000000},"
   "{\"content_id\":\"tt0903747\",\"content_type\":\"series\","
    "\"name\":\"Breaking Bad\",\"poster\":\"\",\"poster_shape\":\"POSTER\","
    "\"background\":null,\"description\":\"\",\"release_info\":\"2008-2013\","
    "\"imdb_rating\":\"9.5\",\"genres\":[\"Drama\",\"Thriller\"],"
    "\"addon_base_url\":null,\"added_at\":1757000000000},"
   "{\"content_id\":\"tt1375666\",\"content_type\":\"movie\","
    "\"name\":\"Inception\",\"poster\":\"https://art/in.jpg\","
    "\"release_info\":\"2010\",\"imdb_rating\":8.8,\"genres\":[],"
    "\"added_at\":\"2026-09-01T10:00:00+00:00\"}]";

// Watched: a movie, a whole series and TWO episodes. The episodes can't become
// "watched series" — trakt.c skips the row with "episode" for the same reason,
// and without that an episode of an eight-season show would mark the whole work.
static const char *VISTOS =
  "[{\"content_id\":\"tt0111161\",\"content_type\":\"movie\","
    "\"title\":\"The Shawshank Redemption\",\"season\":null,\"episode\":null,"
    "\"watched_at\":\"2026-08-30T21:15:00+00:00\"},"
   "{\"content_id\":\"tt0903747\",\"content_type\":\"series\","
    "\"title\":\"Breaking Bad\",\"season\":1,\"episode\":1,"
    "\"watched_at\":1756100000000},"
   "{\"content_id\":\"tt0903747\",\"content_type\":\"series\","
    "\"title\":\"Breaking Bad\",\"season\":1,\"episode\":2,"
    "\"watched_at\":1756200000000},"
   "{\"content_id\":\"tt0944947\",\"content_type\":\"series\","
    "\"title\":\"Game of Thrones\",\"season\":null,\"episode\":null,"
    "\"watched_at\":1756300000000}]";

int main(void) {
  static const char *SEMENTE[3] = { "tt0111161", "tt4154796", "tt0068646" };
  static const char *OUTRA[2]   = { "tt0816692", "tt0109830" };

  printf("biblioteca da conta chega ao catalogo:\n");
  semear(SEMENTE, 3);
  confere("as tres linhas da conta sao lidas", contalib_ler_biblioteca(BIB), 3);
  confere("a conta e reconhecida como fonte", contalib_tem_conta(), 1);
  // THIS IS THE CASE THAT FAILED. Before, the body was counted and freed; the
  // catalog kept the three discovery titles and no mark.
  confere("aplicar marca e acrescenta", contalib_aplicar_catalogo(), 3);
  confere("o catalogo cresceu com os dois que faltavam", cat_n(), 5);
  confere("o que ja estava no catalogo so recebeu a marca",
          naListaDe("tt0111161"), 1);
  confere("o que faltava entrou marcado", naListaDe("tt0903747"), 1);
  confere("o terceiro tambem", naListaDe("tt1375666"), 1);
  confere("a semente que nao esta na conta continua sem marca",
          naListaDe("tt4154796"), 0);

  printf("\ncampos da linha:\n");
  confereTexto("nome vira titulo", item(0)->titulo, "Inception");
  confereTexto("tipo normalizado", item(1)->tipo, "series");
  // Order by added_at DESCENDING: Inception (ISO from September/2026) in front,
  // then Breaking Bad and Shawshank. If the ISO `added_at` were read with
  // js_num, it would become the year 2026 in ms (1970) and Inception would fall
  // to the end.
  confereTexto("ISO em added_at ordena junto com os numericos",
               item(2)->titulo, "The Shawshank Redemption");
  confereTexto("release_info vira meta", item(2)->meta, "1994");
  confereTexto("generos compostos com o tipo",
               item(2)->genero, "Filme · Drama · Crime");
  confereTexto("genres vazio deixa so o tipo", item(0)->genero, "Filme");
  confere("imdb_rating vira porcentagem", item(2)->nota, 93);
  confere("imdb_rating como string tambem", item(1)->nota, 95);
  confereTexto("poster vazio cai no metahub medium", catDe("tt0903747")->poster,
               "https://images.metahub.space/poster/medium/tt0903747/img");
  confereTexto("background null tambem", catDe("tt0903747")->backdrop,
               "https://images.metahub.space/background/medium/tt0903747/img");
  confereTexto("poster da conta e preservado", catDe("tt1375666")->poster,
               "https://art/in.jpg");

  printf("\nlista remota vazia NAO e delecao (secao 1.6, regra 1):\n");
  confere("array vazio e recusado", contalib_ler_biblioteca("[]"), -1);
  confere("e a lista guardada sobrevive", contalib_n(), 3);
  confere("resposta que nao e array e recusada",
          contalib_ler_biblioteca("{\"code\":\"PGRST202\"}"), -1);
  confere("a lista continua de pe", contalib_n(), 3);
  confere("e a fonte continua sendo a conta", contalib_tem_conta(), 1);

  printf("\nreconciliacao depois de a descoberta trocar o catalogo:\n");
  confere("nada a refazer com o catalogo intacto", (contalib_reconciliar(), cat_n()), 5);
  confere("a marca continua onde estava", naListaDe("tt1375666"), 1);
  // cat_definir_tudo: discovery publishes a NEW catalog and everything the
  // account added disappears. Without reconciling, the Library emptied itself
  // about 20 s after startup.
  semear(OUTRA, 2);
  confere("depois da troca, a conta sumiu do catalogo",
          cat_indice_por_imdb("tt0903747"), -1);
  contalib_reconciliar();
  confere("a reconciliacao repos os tres", cat_n(), 5);
  confere("marcados de novo", naListaDe("tt0111161"), 1);
  confere("inclusive o que so existia na conta", naListaDe("tt1375666"), 1);

  printf("\nvistos da conta alimentam o historico:\n");
  confere("as quatro linhas sao lidas", contalib_ler_vistos(VISTOS), 4);
  confere("so as de titulo inteiro marcam", contalib_aplicar_vistos(), 2);
  confere("o filme foi marcado", histTem("tt0111161"), 1);
  confere("a serie sem episodio tambem", histTem("tt0944947"), 1);
  confere("os episodios NAO marcaram a serie inteira", histTem("tt0903747"), 0);
  confere("vistos vazio tambem e recusado", contalib_ler_vistos("[]"), -1);
  confere("e os guardados sobrevivem", contalib_n_vistos(), 4);

  printf("\nsair da conta apaga tudo:\n");
  contalib_esquecer();
  confere("sem itens", contalib_n(), 0);
  confere("sem vistos", contalib_n_vistos(), 0);
  confere("e o selo volta a nao dizer CONTA", contalib_tem_conta(), 0);
  contalib_reconciliar();   // nao pode explodir nem reescrever nada
  confere("reconciliar sem conta nao mexe no catalogo", cat_n(), 5);

  printf("\nconta com mais que o teto guarda os MAIS RECENTES (Owlphibia29):\n");
  // 205 in the counter and the just-saved title vanishing: the CONTALIB_MAX cut
  // was made in the response order. Here the server answers from OLDEST to
  // newest (the worst case), with CONTALIB_MAX + 40 rows and ONE repeated (two
  // overlapping pages), and the newest of all must stay.
  {
    int total = CONTALIB_MAX + 40, i, achouNovo = 0, achouVelho = 0;
    size_t cap = (size_t)(total + 1) * 200u + 16u, k = 0;
    char *json = (char *)malloc(cap);
    k += (size_t)snprintf(json + k, cap - k, "[");
    for (i = 0; i < total; i++)
      k += (size_t)snprintf(json + k, cap - k,
                            "%s{\"content_id\":\"tt%07d\",\"content_type\":\"movie\","
                            "\"name\":\"T%d\",\"added_at\":%lld}",
                            i ? "," : "", 1000000 + i, i,
                            1700000000000LL + (long long)i * 1000LL);
    // The repeated one: the same older row again, even older.
    k += (size_t)snprintf(json + k, cap - k,
                          ",{\"content_id\":\"tt%07d\",\"content_type\":\"movie\","
                          "\"name\":\"T0\",\"added_at\":1}]", 1000000);
    confere("guarda exatamente o teto", contalib_ler_biblioteca(json), CONTALIB_MAX);
    for (i = 0; i < contalib_n(); i++) {
      if (!strcmp(item(i)->id, "tt1000539")) achouNovo = 1;   // o ultimo salvo
      if (!strcmp(item(i)->id, "tt1000000")) achouVelho = 1;
    }
    confere("o titulo salvo por ultimo esta la", achouNovo, 1);
    confere("o mais antigo e que saiu", achouVelho, 0);
    confereTexto("e ele abre a lista (ordem da lista = mais novo primeiro)",
                 item(0)->titulo, "T539");
    confereTexto("o mais velho que ficou fecha a lista",
                 item(CONTALIB_MAX - 1)->titulo, "T40");
    free(json);
  }
  contalib_esquecer();

  printf("\n%s\n", falhas ? "FALHOU" : "PASSOU");
  return falhas ? 1 : 0;
}
