// Discover relevance (src/vitrine.c). Run by tests/vitrine_rel.sh.
#include "../src/vitrine.c"

static int falhas = 0;
#define CONFERE(c, ...) do { if (!(c)) { falhas++; printf("FALHA: " __VA_ARGS__); printf("\n"); } } while (0)

static int contagem(void) {
  char url[80];
  snprintf(url, sizeof url, "http://127.0.0.1:%s/count", getenv("VT_PORTA"));
  char *c = rede_baixar(url, 5);
  int n = c ? (int)js_num(c, NULL, "ids", -1) : -1;
  free(c);
  return n;
}

static void item(VItem *v, long id, const char *tipo) {
  memset(v, 0, sizeof *v);
  v->tmdb = id;
  snprintf(v->tipo, sizeof v->tipo, "%s", tipo);
  snprintf(v->id, sizeof v->id, "tmdb:%ld", id);
  snprintf(v->titulo, sizeof v->titulo, "T%ld", id);
}

int main(void) {
  const char *dir = getenv("NUVIO_DADOS");
  dados_iniciar(".");
  if (!dir || strcmp(dados_dir(), dir)) { printf("FALHA: NUVIO_DADOS\n"); return 1; }
  desc_tmdb_definir("0123456789abcdef0123456789abcdef");

  // 1. IMDb ids: asked once, in parallel, kept on disk; "no imdb" remembered.
  VItem v[12];
  for (int i = 0; i < 11; i++) item(&v[i], 100 + i, i % 2 ? "series" : "movie");
  item(&v[11], 404, "movie");
  resolverImdb(v, 12);
  CONFERE(!strcmp(v[0].imdb, "tt100") && !strcmp(v[5].imdb, "tt105"), "resolved: %s %s", v[0].imdb, v[5].imdb);
  CONFERE(v[11].imdb[0] == 0, "no imdb stays empty: %s", v[11].imdb);
  CONFERE(contagem() == 12, "12 asked: %d", contagem());
  { char *t = dados_ler(VT_MAPA_ARQ);
    CONFERE(t && strstr(t, "s 101 tt101") && strstr(t, "m 404 -"), "saved: %s", t ? t : "(null)");
    free(t); }
  // A fresh run reads the file and asks nothing.
  pthread_mutex_lock(&mapaTrava); nMapa = 0; mapaLido = 0; pthread_mutex_unlock(&mapaTrava);
  for (int i = 0; i < 12; i++) v[i].imdb[0] = 0;
  resolverImdb(v, 12);
  CONFERE(!strcmp(v[3].imdb, "tt103") && contagem() == 12, "from disk: %s, asked %d", v[3].imdb, contagem());
  { CatItem ci; comoItem(&v[3], &ci);
    CONFERE(!strcmp(ci.imdb, "tt103") && ci.tmdb == 103, "card id %s", ci.imdb); }

  // 2. Top picks: 11 is recommended by all three seeds, 10 by two (ranks 1, 3),
  // seed 2 never comes back.
  nSementes = 3; sementesQuando = time(NULL);
  sementes[0] = (Semente){1, 0, "Seed One"};
  sementes[1] = (Semente){2, 0, "Seed Two"};
  sementes[2] = (Semente){3, 1, "Seed Show"};
  VItem *e = NULL;
  int n = escolhas(&e);
  CONFERE(n == 5, "picks: %d", n);
  if (n == 5) {
    CONFERE(e[0].tmdb == 11 && e[1].tmdb == 10, "order: %ld %ld", e[0].tmdb, e[1].tmdb);
    for (int i = 0; i < n; i++) CONFERE(e[i].tmdb != 2, "seed came back");
  }
  free(e);

  // 3. Because you watched: latest movie seed, latest show seed.
  char tit[96] = "";
  n = porque(0, &e, tit, sizeof tit);
  CONFERE(n == 4 && strstr(tit, "Seed One"), "because movie: %d %s", n, tit);
  free(e);
  n = porque(1, &e, tit, sizeof tit);
  CONFERE(n == 2 && strstr(tit, "Seed Show"), "because show: %d %s", n, tit);
  free(e);

  // 4. Adopting a row drops watched titles (not in the Top 10).
  pthread_mutex_lock(&trava);
  pag[0].n = 2; nivel = 0;
  for (int k = 0; k < 2; k++) {
    VFil *f = &pag[0].fil[k];
    memset(f, 0, sizeof *f);
    f->tipo = FIL_POSTER; f->estado = E_CARREGANDO; f->top = k == 1;
    f->pend = calloc(VT_ITENS, sizeof(VItem)); f->pendN = 3; f->pendPronto = 1;
    for (int i = 0; i < 3; i++) { item(&f->pend[i], 200 + i, "movie");
                                  snprintf(f->pend[i].imdb, 16, "tt%d", 200 + i); }
  }
  pthread_mutex_unlock(&trava);
  cat_historico_definir_id("tt201", "movie", 1);
  vitrine_atualizar(0.016f, 1000);
  CONFERE(pag[0].fil[0].n == 2 && pag[0].fil[0].it[1].tmdb == 202, "watched dropped: n=%d", pag[0].fil[0].n);
  CONFERE(pag[0].fil[1].n == 3, "top 10 keeps it: n=%d", pag[0].fil[1].n);

  printf(falhas ? "%d falha(s)\n" : "ok\n", falhas);
  fflush(stdout);
  _exit(falhas ? 1 : 0);
}
