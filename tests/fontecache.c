// The per-channel source cache and the guide neighbors' prefetch.
//
// WHY THIS TEST EXISTS. fontecache.c's rules are the kind that fails silently:
// an expired entry that is served plays a dead link "that looks fresh"; a
// prefetch that doesn't yield delays the channel the person just asked for; a
// half list stored as whole makes a channel lose sources with no error in the
// log. No screen shows this. So each rule is exercised here, with the clock in
// hand and the network faked.
//
// The network is a DOUBLE of addons_consultar that blocks until the test lets
// go — that's how "in progress", "yielded" and "discarded" are observed without
// sleeping and waiting for chance. addons_ocupado and player_carregando are
// doubles too: they are the prefetch's INPUTS, and the test controls them.
#include <stdio.h>
#include <string.h>
#include <assert.h>
#include <unistd.h>
#include <pthread.h>
#include <SDL2/SDL_stdinc.h>

static Uint32 relogio = 100000;
static Uint32 relogioTeste(void) { return relogio; }
#define FC_AGORA() relogioTeste()
#include "../src/fontecache.c"

// --- dubles ------------------------------------------------------------------------

static int buscaOcupada;
static int playerCarregando;
int addons_ocupado(void)       { return buscaOcupada; }
int player_carregando(void)    { return playerCarregando; }
int addons_n(void)             { return 3; }
static int pluginsLigados;
int plugins_ativos(void)       { return pluginsLigados; }
int plugins_consultar(const char *imdb, const char *tipo, Stream **saida) {
  Stream *l = calloc(1, sizeof(Stream));
  (void)tipo;
  snprintf(l->url, sizeof l->url, "https://plugin/%s", imdb);
  *saida = l;
  return 1;
}

// The "network": three addons, each waiting for the test to let go (`solto[k]`)
// or for cancellation. Records what it saw for the test to check.
static pthread_mutex_t redeTrava = PTHREAD_MUTEX_INITIALIZER;
static int solto[3];
static int consultas;            // quantas vezes foi chamada
static char ultimoId[64];        // id da ultima chamada
static int dentro;               // 1 while a call is blocked
static int addonsPerguntados;    // how far the last call got
static int ignoraCancel;         // returns a list even when cancelled (simulates the race)
static int fontesPorConsulta = 2;

static void soltarTudo(void) {
  pthread_mutex_lock(&redeTrava);
  solto[0] = solto[1] = solto[2] = 1;
  pthread_mutex_unlock(&redeTrava);
}
static void prenderTudo(void) {
  pthread_mutex_lock(&redeTrava);
  solto[0] = solto[1] = solto[2] = 0;
  pthread_mutex_unlock(&redeTrava);
}
static void soltarAddon(int k) {
  pthread_mutex_lock(&redeTrava); solto[k] = 1; pthread_mutex_unlock(&redeTrava);
}

int addons_consultar(const char *id, const char *tipo, const char *base, int fios,
                     int (*cancelado)(void *), void *ctx, Stream **saida) {
  int k, n = 0, i;
  (void)base;
  Stream *l;
  (void)fios;
  // the guide's prefetch asks for the same type as tocarCanal; the spotlight's
  // for the title's (fontecache_engatilhar_vod)
  assert(!strcmp(tipo, "tv") || !strcmp(tipo, "series") || !strcmp(tipo, "movie"));
  *saida = NULL;
  pthread_mutex_lock(&redeTrava);
  consultas++;
  snprintf(ultimoId, sizeof ultimoId, "%s", id);
  dentro = 1;
  addonsPerguntados = 0;
  pthread_mutex_unlock(&redeTrava);
  for (k = 0; k < 3; k++) {
    for (;;) {
      int s, c = cancelado ? cancelado(ctx) : 0;
      pthread_mutex_lock(&redeTrava); s = solto[k]; pthread_mutex_unlock(&redeTrava);
      if (s || c) break;
      usleep(500);
    }
    if (!ignoraCancel && cancelado && cancelado(ctx)) {
      pthread_mutex_lock(&redeTrava); dentro = 0; pthread_mutex_unlock(&redeTrava);
      return -1;
    }
    pthread_mutex_lock(&redeTrava); addonsPerguntados = k + 1; pthread_mutex_unlock(&redeTrava);
  }
  n = fontesPorConsulta;
  l = calloc((size_t)(n > 0 ? n : 1), sizeof(Stream));
  for (i = 0; i < n; i++) snprintf(l[i].url, sizeof l[i].url, "https://x/%s/%d.m3u8", id, i);
  pthread_mutex_lock(&redeTrava); dentro = 0; pthread_mutex_unlock(&redeTrava);
  if (n <= 0) { free(l); return 0; }
  *saida = l;
  return n;
}

// --- apoio -----------------------------------------------------------------------

static int fioVivo(void) {
  int v;
  pthread_mutex_lock(&trava); v = vivo; pthread_mutex_unlock(&trava);
  return v;
}
static int redeDentro(void) {
  int d;
  pthread_mutex_lock(&redeTrava); d = dentro; pthread_mutex_unlock(&redeTrava);
  return d;
}
static int nConsultas(void) {
  int c;
  pthread_mutex_lock(&redeTrava); c = consultas; pthread_mutex_unlock(&redeTrava);
  return c;
}
// Wait with a cap: a test that hangs is worse than one that fails.
static void esperarAte(int (*cond)(void), int quero, const char *oque) {
  int i;
  for (i = 0; i < 4000 && cond() != quero; i++) usleep(1000);
  if (cond() != quero) { fprintf(stderr, "TRAVOU esperando %s\n", oque); assert(0); }
}
static void esperarFio(void)   { esperarAte(fioVivo, 0, "o fio de prefetch terminar"); }
static void esperarDentro(void){ esperarAte(redeDentro, 1, "a rede ser chamada"); }

static Stream *listaDe(int n, const char *marca) {
  Stream *l = calloc((size_t)n, sizeof(Stream));
  int i;
  for (i = 0; i < n; i++) snprintf(l[i].rotulo, sizeof l[i].rotulo, "%s-%d", marca, i);
  return l;
}

// A trigger that has already passed the focus rest and has been advanced.
static void engatilharEAvancar(const char *antes, const char *depois) {
  fontecache_engatilhar(antes, NULL, depois, NULL);
  relogio += FONTECACHE_ESPERA_MS;
  fontecache_avancar();
}

int main(void) {
  Stream *l; int n;

  // 1. HIT, AND A HIT CONSUMES. What goes in comes out the same, only once.
  { Stream *g = listaDe(3, "a");
    fontecache_guardar("canal:a", "tv", g, 3);
    free(g);
    assert(fontecache_n() == 1);
    assert(fontecache_pegar("canal:a", "tv", &l, &n) == FC_ACERTO);
    assert(n == 3 && !strcmp(l[2].rotulo, "a-2"));
    free(l);
    assert(fontecache_pegar("canal:a", "tv", &l, &n) == FC_NADA);
    assert(fontecache_n() == 0); }
  puts("ok  acerto devolve a lista e consome a entrada");

  // 2. THE KEY IS id+type. "channel" and "tv" are both channels but are distinct keys
  //    (tocarCanal asks for "tv"; the cache does not guess).
  { Stream *g = listaDe(1, "b");
    fontecache_guardar("canal:b", "channel", g, 1);
    assert(fontecache_pegar("canal:b", "tv", &l, &n) == FC_NADA);
    assert(fontecache_pegar("canal:b", "channel", &l, &n) == FC_ACERTO);
    free(l); free(g); }
  puts("ok  a chave e id+tipo");

  // 3. WHAT DOES NOT GO IN: movie, empty list, list above the cap.
  { Stream *g = listaDe(FONTECACHE_FONTES_MAX + 1, "c");
    fontecache_guardar("tt1", "movie", g, 2);
    fontecache_guardar("canal:c", "tv", g, 0);
    fontecache_guardar("canal:c", "tv", g, FONTECACHE_FONTES_MAX + 1);
    assert(fontecache_n() == 0);
    fontecache_guardar("canal:c", "tv", g, FONTECACHE_FONTES_MAX);
    assert(fontecache_n() == 1);
    assert(fontecache_pegar("canal:c", "tv", &l, &n) == FC_ACERTO && n == FONTECACHE_FONTES_MAX);
    free(l); free(g); }
  puts("ok  filme, vazio e acima do teto ficam fora; no teto entra");

  // 4. EXPIRY. At the limit it still holds; one ms later it does not — and the memory is released.
  { Stream *g = listaDe(2, "d");
    fontecache_guardar("canal:d", "tv", g, 2);
    relogio += FONTECACHE_VALIDADE_MS;
    assert(fontecache_n() == 1);
    relogio += 1;
    assert(fontecache_n() == 0);
    assert(fontecache_pegar("canal:d", "tv", &l, &n) == FC_NADA);
    { int i, ocupadas = 0;
      pthread_mutex_lock(&trava);
      for (i = 0; i < FONTECACHE_MAX; i++) if (cache[i].lista) ocupadas++;
      pthread_mutex_unlock(&trava);
      assert(ocupadas == 0); }
    free(g); }
  puts("ok  expirada nao e servida e libera a memoria");

  // 5. ENTRY CAP: the fifth evicts the OLDEST, and only it.
  { Stream *g = listaDe(1, "e");
    char id[16]; int k;
    for (k = 0; k < FONTECACHE_MAX + 1; k++) {
      snprintf(id, sizeof id, "canal:e%d", k);
      fontecache_guardar(id, "tv", g, 1);
      relogio += 10;
    }
    assert(fontecache_n() == FONTECACHE_MAX);
    assert(fontecache_pegar("canal:e0", "tv", &l, &n) == FC_NADA);
    for (k = 1; k < FONTECACHE_MAX + 1; k++) {
      snprintf(id, sizeof id, "canal:e%d", k);
      assert(fontecache_pegar(id, "tv", &l, &n) == FC_ACERTO);
      free(l);
    }
    // Storing the same id AGAIN replaces it, does not duplicate.
    fontecache_guardar("canal:e9", "tv", g, 1);
    fontecache_guardar("canal:e9", "tv", g, 1);
    assert(fontecache_n() == 1);
    assert(fontecache_pegar("canal:e9", "tv", &l, &n) == FC_ACERTO); free(l);
    free(g); }
  puts("ok  teto de entradas expulsa a mais antiga; mesmo id substitui");

  // 6. THE PREFETCH WAITS FOR THE FOCUS TO REST, and fetches the one BELOW first.
  soltarTudo();
  fontecache_engatilhar("canal:cima", NULL, "canal:baixo", NULL);
  usleep(20000);
  assert(nConsultas() == 0);                       // 0 ms: segurando a seta
  relogio += FONTECACHE_ESPERA_MS - 1;
  fontecache_avancar();
  usleep(20000);
  assert(nConsultas() == 0);
  relogio += 1;
  fontecache_avancar();
  esperarFio();
  assert(nConsultas() == 1 && !strcmp(ultimoId, "canal:baixo"));
  fontecache_avancar();                            // the second neighbor's turn
  esperarFio();
  assert(nConsultas() == 2 && !strcmp(ultimoId, "canal:cima"));
  assert(fontecache_n() == 2);
  fontecache_avancar();                            // nada pendente: nada acontece
  usleep(20000);
  assert(nConsultas() == 2);
  puts("ok  prefetch arranca so com o foco parado, de baixo antes de cima, um por vez");

  // 7. A NEIGHBOR ALREADY IN THE CACHE IS NOT REQUESTED AGAIN. The end of the list (NULL) neither.
  engatilharEAvancar(NULL, "canal:baixo");
  usleep(20000);
  assert(nConsultas() == 2 && !fioVivo());
  assert(fontecache_pegar("canal:baixo", "tv", &l, &n) == FC_ACERTO); free(l);
  assert(fontecache_pegar("canal:cima", "tv", &l, &n) == FC_ACERTO); free(l);
  puts("ok  vizinho ja guardado e ponta da lista nao geram requisicao");

  // 8. DOES NOT START while the main search is busy or the player is loading.
  buscaOcupada = 1;
  fontecache_engatilhar("canal:f", NULL, NULL, NULL);
  relogio += FONTECACHE_ESPERA_MS;
  fontecache_engatilhar("canal:f", NULL, NULL, NULL);          // again, now with the rest elapsed
  relogio += FONTECACHE_ESPERA_MS;
  usleep(20000);
  assert(nConsultas() == 2);
  buscaOcupada = 0;
  playerCarregando = 1;
  fontecache_avancar();
  usleep(20000);
  assert(nConsultas() == 2);
  playerCarregando = 0;
  fontecache_avancar();                            // now it does: it was the pending one from before
  esperarFio();
  assert(nConsultas() == 3 && !strcmp(ultimoId, "canal:f"));
  assert(fontecache_pegar("canal:f", "tv", &l, &n) == FC_ACERTO); free(l);
  puts("ok  busca real ocupada ou player carregando seguram o prefetch, que sai depois");

  // 9. IN PROGRESS IS ADOPTABLE; the real request for the SAME channel waits instead of repeating.
  prenderTudo();
  engatilharEAvancar(NULL, "canal:g");
  esperarDentro();
  assert(fontecache_pegar("canal:g", "tv", &l, &n) == FC_EM_CURSO);
  assert(fontecache_pegar("canal:z", "tv", &l, &n) == FC_NADA);
  assert(fontecache_pegar("canal:g", "channel", &l, &n) == FC_NADA);   // tipo diferente
  soltarTudo();
  esperarFio();
  assert(fontecache_pegar("canal:g", "tv", &l, &n) == FC_ACERTO && n == 2); free(l);
  puts("ok  prefetch em curso e visivel como EM_CURSO e vira acerto quando chega");

  // 10. REAL REQUEST FOR ANOTHER CHANNEL: the prefetch YIELDS — it stops asking the
  //     remaining addons, stops being adoptable and stores nothing.
  prenderTudo();
  engatilharEAvancar(NULL, "canal:h");
  esperarDentro();
  soltarAddon(0);                                  // um addon respondeu
  usleep(20000);
  fontecache_ceder();                              // which is what dispararBusca does
  assert(fontecache_pegar("canal:h", "tv", &l, &n) == FC_NADA);   // nao adota cancelado
  esperarFio();
  assert(addonsPerguntados == 1);                  // os outros dois nem foram perguntados
  assert(fontecache_n() == 0);
  puts("ok  pedido real faz o prefetch ceder: sem addons a mais, sem lista pela metade");

  // 11. THE RACE: cancelled AFTER the query's last check, which still
  //     returns a list. The cache has its own guard and discards it anyway.
  ignoraCancel = 1;
  prenderTudo();
  engatilharEAvancar(NULL, "canal:i");
  esperarDentro();
  fontecache_ceder();
  soltarTudo();
  esperarFio();
  assert(fontecache_n() == 0);
  ignoraCancel = 0;
  puts("ok  lista que chega depois de ceder e descartada");

  // 12. THE FOCUS CHANGED: a prefetch in progress that is still a neighbor continues; one that is no
  //     longer a neighbor yields. And while one is in flight, no other starts.
  prenderTudo();
  engatilharEAvancar("canal:j", "canal:k");        // arranca k
  esperarDentro();
  assert(!strcmp(ultimoId, "canal:k"));
  { int antes = nConsultas();
    fontecache_engatilhar("canal:k", NULL, "canal:m", NULL);   // k is still a neighbor: continues
    relogio += FONTECACHE_ESPERA_MS; fontecache_avancar();
    usleep(20000);
    assert(nConsultas() == antes && fioVivo());
    assert(fontecache_pegar("canal:k", "tv", &l, &n) == FC_EM_CURSO);
    fontecache_engatilhar("canal:p", NULL, "canal:q", NULL);   // k saiu da vizinhanca: cede
    relogio += FONTECACHE_ESPERA_MS; fontecache_avancar();
    usleep(20000);
    assert(nConsultas() == antes);                 // nada novo enquanto k nao sai
    assert(fontecache_pegar("canal:k", "tv", &l, &n) == FC_NADA);
    soltarTudo();
    esperarFio();
    assert(fontecache_n() == 0);                   // k cedeu: nada guardado
    fontecache_avancar();                          // agora q, depois p
    esperarFio();
    assert(nConsultas() == antes + 1 && !strcmp(ultimoId, "canal:q")); }
  puts("ok  foco novo mantem o prefetch que ainda e vizinho e cede o que nao e");

  // 13. WITHOUT ADDONS, nothing is triggered. (the stub's addons_n is fixed; the empty case
  //     is covered by the guard in addons_consultar, which returns 0 with no addon.)
  //     SHUTDOWN with a prefetch in flight: yields, joins and empties.
  prenderTudo();
  fontecache_avancar();                            // p, pendente do passo 12
  esperarDentro();
  fontecache_encerrar();
  assert(!fioVivo() && fontecache_n() == 0);
  assert(fontecache_pegar("canal:p", "tv", &l, &n) == FC_NADA);
  puts("ok  encerrar com prefetch no ar cede, junta o fio e esvazia");

  // 14. THE SPOTLIGHT'S RESUME (VOD): waits for the rest, asks addons AND
  //     plugins, serves the list once, keeps it past the channel validity and
  //     drops it past its own; a fresh list is not fetched again.
  soltarTudo();
  pluginsLigados = 1;
  { int antes = nConsultas();
    fontecache_engatilhar_vod("tt0000009:2:3", "series");
    fontecache_avancar();                          // before the rest: nothing
    usleep(20000);
    assert(nConsultas() == antes);
    relogio += FONTECACHE_ESPERA_MS; fontecache_avancar();
    esperarFio();
    assert(nConsultas() == antes + 1 && !strcmp(ultimoId, "tt0000009:2:3"));
    relogio += FONTECACHE_VALIDADE_MS + 1000;     // past a channel's life, inside VOD's
    fontecache_engatilhar_vod("tt0000009:2:3", "series");
    relogio += FONTECACHE_ESPERA_MS; fontecache_avancar();
    usleep(20000);
    assert(nConsultas() == antes + 1);             // still fresh: not asked again
    assert(fontecache_pegar("tt0000009:2:3", "series", &l, &n) == FC_ACERTO);
    assert(n == fontesPorConsulta + 1 && !strncmp(l[n - 1].url, "https://plugin/", 15));
    free(l);
    assert(fontecache_pegar("tt0000009:2:3", "series", &l, &n) == FC_NADA);   // consumed
    fontecache_engatilhar_vod("tt0000008", "movie");
    relogio += FONTECACHE_ESPERA_MS; fontecache_avancar();
    esperarFio();
    relogio += FONTECACHE_VALIDADE_VOD_MS + 1000;
    assert(fontecache_pegar("tt0000008", "movie", &l, &n) == FC_NADA); }   // expired
  pluginsLigados = 0;
  fontecache_encerrar();
  puts("ok  retomada do destaque: espera, pede addons e plugins, serve uma vez, expira");

  puts("fontecache: tudo ok");
  return 0;
}
