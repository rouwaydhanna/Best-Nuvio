// Where the person was on the home: survives REASSEMBLY and dies on CLOSING.
//
// Two things this file charges for, which no other test sees:
//   (a) `colunaLembrada[]` and `scrollX[]` cross a reassembly — it was what
//       died in focus_iniciar's memset, and the defect focus.h says the
//       structure exists to avoid. It is the "go to the detail and come back", and also the
//       ~16 republications the discovery does at startup;
//   (b) #95: REOPENING THE APP returns no column at all. Every row starts on the
//       first poster and nothing is written to disk about it — neither by
//       home_encerrar nor by a stopped focus.
//
// No window, network or TV, like tests/home_layout.c: includes src/home.c directly.
#include <assert.h>
#include "../src/home.c"

void cachearte_marcar_grupo(int grupo, const char *url, int variante, int essencial, int emUso) {
  (void)grupo; (void)url; (void)variante; (void)essencial; (void)emUso;
}
void cachearte_limpar_referencias_grupo(int grupo) { (void)grupo; }
void cachearte_estatisticas_pedir(void) {}
void tex_cache_marcar_larg(int grupo, const char *url, float larg, int essencial, int emUso) {
  (void)grupo; (void)url; (void)larg; (void)essencial; (void)emUso;
}
int tex_falhou(const char *url) { (void)url; return 0; }
int tex_largura_fonte(const char *url) { (void)url; return 0; }
Uint32 SDL_GetTicks(void) { return 0; }

// IN-MEMORY DISK STUB, and not the empty stubs of home_layout.c: here the
// write/read cycle IS the subject of the test, so dados_gravar has to return
// afterwards what it received before. A real file in /tmp would give the same
// proof and also leave garbage between runs.
#define TESTE_MAX_ARQ 8
static char *arqNome[TESTE_MAX_ARQ], *arqDado[TESTE_MAX_ARQ];
static int   nArq;

char *dados_ler(const char *nome) {
  for (int i = 0; i < nArq; i++)
    if (!strcmp(arqNome[i], nome)) return strdup(arqDado[i]);
  return NULL;
}
// How many times home-pos.txt (or any successor of it) was written. #95
// demands ZERO: see block (b).
static int gravouPos;
int dados_gravar(const char *nome, const char *conteudo) {
  if (strstr(nome, "home-pos")) gravouPos++;
  for (int i = 0; i < nArq; i++)
    if (!strcmp(arqNome[i], nome)) {
      free(arqDado[i]); arqDado[i] = strdup(conteudo); return 1;
    }
  if (nArq >= TESTE_MAX_ARQ) return 0;
  arqNome[nArq] = strdup(nome); arqDado[nArq] = strdup(conteudo); nArq++;
  return 1;
}
// The home position is written through HERE, and not through dados_gravar: the only difference
// between the two is when Tizen flushes to IndexedDB (see
// dados_gravar_leve), which does not exist in this test. The stub delegates so there are not
// two copies of the fake disk — with two, writing through one path and reading through the
// other would start returning NULL and the test would blame the home, not the stub.
int dados_gravar_leve(const char *nome, const char *conteudo) {
  return dados_gravar(nome, conteudo);
}
// NULL on purpose, as in home_layout.c: fileiras.c exits early in carregar() and
// the local choice is born empty, which is the state of someone who never opened the app.
char *dados_caminho(char *dst, unsigned tam, const char *nome) {
  (void)dst; (void)tam; (void)nome; return NULL;
}
int   dados_apagar(const char *nome) { (void)nome; return 1; }
void  dados_marcar_sujo(int leve) { (void)leve; }
void  sync_proteger_ajustes_locais(void) {}
int   perfis_ativo(void) { return 1; }
const char *addons_base_por_id(const char *id) { (void)id; return ""; }
const char *addons_nome_por_id(const char *id) { (void)id; return ""; }

// Index of the row with key `chave`, or -1.
static int idx(const char *chave) {
  for (int r = 0; r < nFileiras; r++)
    if (!strcmp(fileiras[r].chave, chave)) return r;
  return -1;
}

// "Freshly opened app" state: focus zeroed and scroll at zero, with the live
// tables empty. It is exactly what home_iniciar leaves before the
// first assembly — and, since #95, it is ALL it leaves: there is no disk
// read to imitate here.
static void reabrir(void) {
  memset(&foco, 0, sizeof foco);
  memset(scrollX, 0, sizeof scrollX);
  memset(velX, 0, sizeof velX);
  nPosViva = 0; posVivaFoco[0] = 0; posVivaCol = 0;
}

static void montar(CatItem *itens, CatFileira *fils, int n) {
  cat_definir_tudo(itens, 48, fils, n);
  filsAplicadas = -1;          // forces the reassembly even without a catalog change
  sincronizarFileiras();
}

int main(void) {
  // The cap at the maximum: the factory limit (7) would cut rows and change the
  // set between one assembly and another, which is precisely what case (b)
  // wants to isolate.
  fil_definir_limite(FIL_LIMITE_MAX);

  CatItem *itens = calloc(48, sizeof *itens);
  CatFileira ontem[6] = {0}, hoje[6] = {0};
  assert(itens);
  for (int i = 0; i < 6; i++) {
    snprintf(ontem[i].chave,  sizeof ontem[i].chave,  "pos_%d", i);
    snprintf(ontem[i].titulo, sizeof ontem[i].titulo, "Lista %d", i);
    snprintf(ontem[i].base,   sizeof ontem[i].base,   "https://example.invalid/addon");
    snprintf(ontem[i].tipo,   sizeof ontem[i].tipo,   "movie");
    snprintf(ontem[i].catId,  sizeof ontem[i].catId,  "pos%d", i);
    ontem[i].ini = i * 4; ontem[i].n = 4;
    hoje[i] = ontem[i];
    snprintf(hoje[i].chave, sizeof hoje[i].chave, "outra_%d", i);
    snprintf(hoje[i].catId, sizeof hoje[i].catId, "outra%d", i);
  }
  for (int i = 0; i < 48; i++) snprintf(itens[i].imdb, sizeof itens[i].imdb, "tt-item-%d", i);

  montar(itens, ontem, 6);
  int alvo = idx("pos_3"), vizinha = idx("pos_1");
  assert(alvo > 0 && vizinha >= 0 && alvo != vizinha);

  // The person stopped at column 2 of "pos_3", and had already been at column 3 of
  // "pos_1" — and it is this second one that only `colunaLembrada[]` knows.
  foco.fileira = alvo; foco.coluna = 2;
  foco.colunaLembrada[alvo] = 2;
  foco.colunaLembrada[vizinha] = 3;
  scrollX[alvo] = 240.0f;

  // --- (a) colunaLembrada crosses the reassembly ----------------------------
  //
  // Swapping two rows changes the catalog revision, so the
  // assembly really runs and the INDICES move — which is the point: storing by
  // index would hand one row's column to another row.
  { CatFileira t = ontem[1]; ontem[1] = ontem[4]; ontem[4] = t; }
  cat_definir_tudo(itens, 48, ontem, 6);
  sincronizarFileiras();
  alvo = idx("pos_3"); vizinha = idx("pos_1");
  assert(alvo >= 0 && vizinha >= 0);
  assert(foco.fileira == alvo && foco.coluna == 2);
  assert(scrollX[alvo] == 240.0f);
  assert(foco.colunaLembrada[vizinha] == 3);
  // And the column memory does what focus.h promises again: going down and up
  // returns column 3, not column 0.
  foco.fileira = vizinha; foco.coluna = foco.colunaLembrada[vizinha];
  assert(foco.coluna == 3);

  // The incremental response for the same key inserts another item before the focus.
  // The column changes, but the ID that was focused is still the same.
  { CatItem *mudam = calloc(48, sizeof *mudam);
    assert(mudam);
    memcpy(mudam, itens, sizeof *mudam * 48);
    { CatItem t = mudam[12]; mudam[12] = mudam[14]; mudam[14] = t; }
    foco.fileira = idx("pos_3"); foco.coluna = 2;
    cat_definir_tudo(mudam, 48, ontem, 6);
    sincronizarFileiras();
    assert(foco.coluna == 0);
    free(mudam);
  }

  // --- (b) #95: reopening starts at the first poster --------------------------
  //
  // The person closes the app at column 2 of "pos_3", with the row scrolled 240 px.
  // Reopening has to return the WHOLE home at column 0 — it was the literal
  // request in the issue ("I would expect the row to start from the first tile again").
  foco.fileira = alvo; foco.coluna = 2;
  foco.colunaLembrada[alvo] = 2;
  scrollX[alvo] = 240.0f;
  home_encerrar();
  // NO home-pos.txt WAS WRITTEN. This is the side of #95 that an assertion about
  // columns does not cover: as long as the file exists, it is enough for someone to start
  // reading it again at startup for the defect to reappear in full.
  assert(gravouPos == 0);

  reabrir();
  montar(itens, ontem, 6);
  alvo = idx("pos_3"); vizinha = idx("pos_1");
  assert(alvo >= 0 && vizinha >= 0);
  assert(focoHero);
  assert(foco.fileira == 0 && foco.coluna == 0);
  for (int r = 0; r < nFileiras; r++) {
    assert(foco.colunaLembrada[r] == 0);
    assert(scrollX[r] == 0.0f);
  }
  // And it still writes nothing after the home assembles.
  home_encerrar();
  assert(gravouPos == 0);

  // --- (c) #95 again ("It's back", 1.4.3): the CACHE against the NETWORK ---------
  //
  // Startup assembles the home first with the cache's catalog (yesterday's
  // list) and, tens of seconds later on Tizen, with the network's. Since the
  // incremental home (9b17d38, 1.4.2) the reassembly finds each row again by the ID
  // of the item that was in the remembered column — and in a row nobody touched
  // that column is 0, whose item is YESTERDAY'S FIRST. In a list that changes
  // order every day (Top 100, trending) it is today in column 3 or 4, and the
  // remembered column went along: going down to the row landed on the 3rd/4th movie
  // without the person having touched anything in this session.
  reabrir();
  montar(itens, ontem, 6);                   // cache: pos_3 = 12,13,14,15
  alvo = idx("pos_3");
  assert(alvo >= 0 && foco.colunaLembrada[alvo] == 0);
  { CatItem *rede = calloc(48, sizeof *rede);
    assert(rede);
    memcpy(rede, itens, sizeof *rede * 48);
    posCapturar();                           // the frame before the network arrives
    // The network brings the same row reordered: yesterday's first (12) fell
    // to column 3.
    { CatItem t = rede[12]; rede[12] = rede[13]; rede[13] = rede[14];
      rede[14] = rede[15]; rede[15] = t; }
    cat_definir_tudo(rede, 48, ontem, 6);
    sincronizarFileiras();
    for (int r = 0; r < nFileiras; r++) {
      if (foco.colunaLembrada[r] != 0)
        fprintf(stderr, "FALHOU: fileira %s abriu na coluna %d depois da rede\n",
                fileiras[r].chave, foco.colunaLembrada[r]);
      assert(foco.colunaLembrada[r] == 0);
      assert(scrollX[r] == 0.0f);
    }
    assert(focoHero && foco.coluna == 0);
    // Going down from the highlight to the row starts at the first poster.
    foco.fileira = idx("pos_3"); foco.coluna = foco.colunaLembrada[foco.fileira];
    assert(foco.coluna == 0);
    // And what the session chose keeps following the item: the person went to
    // column 2 (item 14 in the network's order) and the list changed again.
    foco.coluna = 2;
    // The snapshot home_atualizar takes every frame, before the discovery
    // thread swaps the catalog block.
    posCapturar();
    { CatItem t = rede[12]; rede[12] = rede[14]; rede[14] = t; }
    cat_definir_tudo(rede, 48, ontem, 6);
    sincronizarFileiras();
    assert(foco.fileira == idx("pos_3") && foco.coluna == 0);
    free(rede);
  }

  free(itens);
  for (int i = 0; i < nArq; i++) { free(arqNome[i]); free(arqDado[i]); }
  puts("home pos: PASS (remontagem guarda coluna, reabrir zera e nao grava, cache x rede nao move coluna — #95)");
  return 0;
}
