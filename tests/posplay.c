// THE NEXT EPISODE CARD, from the OK until the request reaches the router.
//
// Issue #14: "the next episode notice appears, I press OK, and the next one
// doesn't start". The report came with a video, and in the video the card
// DOESN'T EVEN GO AWAY — it stays on screen after the OK. This test covers the
// whole path that app.c consumes: posplay_evento -> posplay_pediu_episodio.
#include "posplay.h"
#include "catalogo.h"
#include "player.h"
#include "sono.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>

static int tecla(int k) {
  SDL_Event e;
  memset(&e, 0, sizeof e);
  e.type = SDL_KEYDOWN;
  e.key.keysym.sym = k;
  return posplay_evento(&e);
}

// STABLE DURATION (#115): the panel only decides after the duration has stood
// still for a few seconds. The cases below fake that time with ten 1 s frames
// at the start of the title, where nothing can come up.
static void aquecer(double dur, int ehSerie) {
  int i;
  for (i = 0; i < 10; i++) posplay_atualizar(1.0f, 500, 0.0, dur, ehSerie, 0, 0);
}

// THE MOVIE DECISION, by the log line (see the long note in main: without
// related titles, posplay_visivel() would say "no" in any case). Runs one
// frame with the output diverted and says whether "[posplay] relacionados em"
// came out.
static int quadroFilmeDecide(float dt, double pos, double dur) {
  char linha[256];
  FILE *f;
  int decidiu = 0, salvo, arq;
  fflush(stdout);
  salvo = dup(fileno(stdout));
  arq = open("/tmp/nuvio-posplay-log.txt", O_WRONLY | O_CREAT | O_TRUNC, 0600);
  if (arq >= 0) {
    dup2(arq, fileno(stdout));
    close(arq);
    posplay_atualizar(dt, 1000, pos, dur, 0, 0, 0);
    fflush(stdout);
    dup2(salvo, fileno(stdout));
  }
  close(salvo);
  f = fopen("/tmp/nuvio-posplay-log.txt", "r");
  if (f) {
    while (fgets(linha, sizeof linha, f))
      if (strstr(linha, "[posplay] relacionados em")) decidiu = 1;
    fclose(f);
  }
  remove("/tmp/nuvio-posplay-log.txt");
  return decidiu;
}

// Leaves the panel up with the series at T5E3, whose next is T5E4.
static void abrirPainel(void) {
  posplay_fechar();
  aquecer(3600.0, 1);
  posplay_atualizar(0.016f, 1000, 3000.0, 3600.0, 1, 0, 1);
  assert(posplay_visivel());
}

int main(void) {
  CatItem c = { 0 };
  CatEp eps[10] = { 0 };
  int i, t = 0, e = 0;

  snprintf(c.tipo, sizeof c.tipo, "series");
  snprintf(c.titulo, sizeof c.titulo, "Game of Thrones");
  snprintf(c.imdb, sizeof c.imdb, "tt0944947");
  c.temporada = 5; c.episodio = 3;      // what is playing
  cat_definir(&c, 1);
  for (i = 0; i < 10; i++) {
    eps[i].temporada = 5; eps[i].episodio = i + 1;
    snprintf(eps[i].nome, sizeof eps[i].nome, "Episodio %d", i + 1);
  }
  cat_definir_episodios(0, eps, 10);
  assert(cat_n_episodios(0) == 10);

  // 1. OK ARMS THE REQUEST. It is issue #14: posplay_evento stored pedT/pedE and
  //    then called posplay_fechar, which zeroed both.
  abrirPainel();
  assert(tecla(SDLK_RETURN) == 1);
  assert(!posplay_visivel());
  assert(posplay_pediu_episodio(&t, &e));
  assert(t == 5 && e == 4);
  assert(!posplay_pediu_episodio(&t, &e));   // consumed only once
  puts("ok  OK arma o proximo episodio");

  // 2. AND THE CARD DOES NOT COME BACK. Without marking it dismissed, the
  //    condition to appear stays true and the panel reopens on the next frame
  //    — which is exactly what the report's video shows.
  posplay_atualizar(0.016f, 1016, 3016.0, 3600.0, 1, 0, 1);
  assert(!posplay_visivel());
  puts("ok  o cartao nao reabre depois do OK");

  // 3. BACK stays on the episode: dismisses without requesting anything.
  posplay_fechar();
  abrirPainel();
  assert(tecla(SDLK_AC_BACK) == 1);
  assert(!posplay_visivel() && !posplay_pediu_episodio(&t, &e));
  posplay_atualizar(0.016f, 1016, 3016.0, 3600.0, 1, 0, 1);
  assert(!posplay_visivel());
  puts("ok  Voltar dispensa sem pedir episodio");

  // 4. DOWN gives the controls back (2) and also requests nothing.
  posplay_fechar();
  abrirPainel();
  assert(tecla(SDLK_DOWN) == 2);
  assert(!posplay_visivel() && !posplay_pediu_episodio(&t, &e));
  puts("ok  Baixo devolve o player sem pedir episodio");

  // 5. FINAL COUNTDOWN. The "A seguir em %d s" header, the 5 s constant and the
  //    block that consumes `fecharEm` had existed from the start; what was
  //    missing was the line that arms the clock, so the panel stayed on "A
  //    seguir" forever and nothing played by itself. In the report's video
  //    that is what you see.
  posplay_fechar();
  aquecer(3600.0, 1);
  posplay_atualizar(0.016f, 1000, 3597.0, 3600.0, 1, 0, 1);   // faltam 3 s
  assert(posplay_visivel());
  posplay_atualizar(0.016f, 1000 + 3100, 3600.0, 3600.0, 1, 0, 1);
  assert(!posplay_visivel());
  assert(posplay_pediu_episodio(&t, &e) && t == 5 && e == 4);
  puts("ok  a contagem final toca o proximo sozinha");

  // 5b. STILL WATCHING? (sono.c). The countdown above was the first episode
  //     started with no key pressed; two more and the fourth countdown asks
  //     instead of playing. OK still plays it; a key press resets the count.
  for (i = 0; i < SONO_AUTO_MAX - 1; i++) {
    posplay_fechar();
    aquecer(3600.0, 1);
    posplay_atualizar(0.016f, 1000, 3597.0, 3600.0, 1, 0, 1);
    posplay_atualizar(0.016f, 1000 + 3100, 3600.0, 3600.0, 1, 0, 1);
    assert(posplay_pediu_episodio(&t, &e));
  }
  posplay_fechar();
  aquecer(3600.0, 1);
  posplay_atualizar(0.016f, 1000, 3597.0, 3600.0, 1, 0, 1);
  posplay_atualizar(0.016f, 1000 + 3100, 3600.0, 3600.0, 1, 0, 1);
  posplay_atualizar(0.016f, 1000 + 9000, 3600.0, 3600.0, 1, 0, 1);
  assert(posplay_visivel() && !posplay_pediu_episodio(&t, &e));
  sono_tecla();
  assert(tecla(SDLK_RETURN) == 1);
  assert(posplay_pediu_episodio(&t, &e) && t == 5 && e == 4);
  puts("ok  depois de 3 episodios sem tecla pergunta se ainda assiste");

  // 5c. SLEEP TIMER "End of episode": the countdown ends and nothing plays.
  posplay_fechar();
  { Uint32 z = 0; while (!sono_fim_episodio()) sono_ciclar(z); }
  aquecer(3600.0, 1);
  posplay_atualizar(0.016f, 1000, 3597.0, 3600.0, 1, 0, 1);
  posplay_atualizar(0.016f, 1000 + 3100, 3600.0, 3600.0, 1, 0, 1);
  assert(!posplay_visivel() && !posplay_pediu_episodio(&t, &e));
  assert(!sono_ligado());
  puts("ok  timer de sono no fim do episodio nao toca o proximo");

  // 6. OUTSIDE THE WINDOW arms no countdown.
  posplay_fechar();
  posplay_atualizar(0.016f, 1000, 1800.0, 3600.0, 1, 0, 0);
  assert(!posplay_visivel());
  posplay_atualizar(0.016f, 1000 + 9000, 1809.0, 3600.0, 1, 0, 0);
  assert(!posplay_pediu_episodio(&t, &e));
  puts("ok  fora da janela nada e armado");

  // 7. LAST EPISODE: there is no next, the panel does not come up.
  posplay_fechar();
  { CatItem u = *cat_item(0);
    u.temporada = 5; u.episodio = 10;
    cat_definir(&u, 1);
    cat_definir_episodios(0, eps, 10); }
  aquecer(3600.0, 1);
  posplay_atualizar(0.016f, 1000, 3597.0, 3600.0, 1, 0, 1);
  assert(!posplay_visivel());
  posplay_atualizar(0.016f, 1000 + 9000, 3600.0, 3600.0, 1, 0, 1);
  assert(!posplay_pediu_episodio(&t, &e));
  puts("ok  ultimo episodio nao oferece proximo");

  // 8. THE PLAYER DECIDES, not the catalog item. Seen only on the TV:
  //    playing T2E8 with the item still pointing at T2E6 (which is how the
  //    series came in, via "Continuar assistindo"), the panel offered T2E7.
  posplay_fechar();
  { CatItem u = *cat_item(0);
    u.temporada = 5; u.episodio = 2;      // the item was left behind
    cat_definir(&u, 1);
    cat_definir_episodios(0, eps, 10); }
  player_abrir(0, NULL);
  player_definir_episodio(5, 8);          // the player is at T5E8
  aquecer(3600.0, 1);
  posplay_atualizar(0.016f, 1000, 3000.0, 3600.0, 1, 0, 1);
  assert(posplay_visivel());
  assert(tecla(SDLK_RETURN) == 1);
  assert(posplay_pediu_episodio(&t, &e));
  assert(t == 5 && e == 9);               // and not 3, the "next" of E2
  puts("ok  o proximo sai do episodio que o player toca");

  // 9. A REAL CREDITS MARKER (janela 2) starts the countdown at once, like
  //    Max/Netflix: 10 s, not the final seconds of the file.
  posplay_fechar();
  aquecer(3600.0, 1);
  posplay_atualizar(0.016f, 1000, 3400.0, 3600.0, 1, 0, 2);   // 200 s left
  assert(posplay_visivel());
  posplay_atualizar(0.016f, 1000 + 9000, 3409.0, 3600.0, 1, 0, 2);
  assert(posplay_visivel() && !posplay_pediu_episodio(&t, &e));
  posplay_atualizar(0.016f, 1000 + 10100, 3410.0, 3600.0, 1, 0, 2);
  assert(!posplay_visivel());
  assert(posplay_pediu_episodio(&t, &e) && t == 5 && e == 9);
  puts("ok  marcador de creditos: contagem de 10 s comeca na hora");

  // 10. WATCH CREDITS: RIGHT moves to it and stops the countdown; OK on it
  //     dismisses without asking for an episode.
  posplay_fechar();
  aquecer(3600.0, 1);
  posplay_atualizar(0.016f, 1000, 3400.0, 3600.0, 1, 0, 2);
  assert(tecla(SDLK_RIGHT) == 1);
  posplay_atualizar(0.016f, 1000 + 20000, 3420.0, 3600.0, 1, 0, 2);
  assert(posplay_visivel() && !posplay_pediu_episodio(&t, &e));
  assert(tecla(SDLK_LEFT) == 1);           // back on Next episode: still stopped
  posplay_atualizar(0.016f, 1000 + 40000, 3440.0, 3600.0, 1, 0, 2);
  assert(posplay_visivel() && !posplay_pediu_episodio(&t, &e));
  assert(tecla(SDLK_RIGHT) == 1);
  assert(tecla(SDLK_RETURN) == 1);
  assert(!posplay_visivel() && !posplay_pediu_episodio(&t, &e));
  posplay_atualizar(0.016f, 1000 + 41000, 3441.0, 3600.0, 1, 0, 2);
  assert(!posplay_visivel());
  puts("ok  Assistir creditos para a contagem e dispensa");

  // THE MOVIE PANEL MUST NOT COME UP AT THE START. Report: "More Like This
  // appears when the movie starts".
  //
  // The credits estimate has a floor of 150 s (PP_FILME_MIN_S). Without a
  // ceiling, that floor became the rule for anything shorter: at second ZERO
  // there was already less left than the window and the panel decided to come
  // up. The same at the initial instant when the pipeline still reports a
  // small duration.
  //
  // THE ASSERTION IS ON THE LOG LINE, not on posplay_visivel(). The movie path
  // is only visible when there are related titles, which come from the network
  // and here are zero — so visibility would say "did not appear" in EVERY case
  // and the test would pass with anything, even with the function turned off.
  // The line "[posplay] relacionados em ..." is printed exactly when the
  // decision fires, which is what this test wants to measure.
  { struct { double dur, pos; int esperado; const char *nome; } casos[] = {
      { 3600.0,    0.0, 0, "filme de 1h no segundo zero" },
      { 3600.0,   30.0, 0, "filme de 1h aos 30 s" },
      {  120.0,    0.0, 0, "video de 2 min no zero — mais curto que o piso" },
      {   80.0,    5.0, 0, "video de 80 s logo no comeco" },
      { 3600.0, 3550.0, 1, "filme de 1h faltando 50 s" },
      {  120.0,  115.0, 1, "video de 2 min faltando 5 s" },
    };
    size_t k2;
    for (k2 = 0; k2 < sizeof casos / sizeof casos[0]; k2++) {
      char linha[256] = "";
      FILE *f;
      int decidiu = 0, salvo, arq;
      posplay_fechar();
      aquecer(casos[k2].dur, 0);
      // dup/dup2 and not freopen("/dev/tty"): the test runs in a pipe in
      // testa-tudo.sh, where /dev/tty does not exist — reopening through it
      // would lose the output of the rest of the file, which is what happened
      // in the first version.
      fflush(stdout);
      salvo = dup(fileno(stdout));
      arq = open("/tmp/nuvio-posplay-log.txt", O_WRONLY | O_CREAT | O_TRUNC, 0600);
      if (arq >= 0) {
        dup2(arq, fileno(stdout));
        close(arq);
        posplay_atualizar(0.016f, 1000, casos[k2].pos, casos[k2].dur, 0, 0, 0);
        fflush(stdout);
        dup2(salvo, fileno(stdout));
      }
      close(salvo);
      f = fopen("/tmp/nuvio-posplay-log.txt", "r");
      if (f) {
        while (fgets(linha, sizeof linha, f))
          if (strstr(linha, "[posplay] relacionados em")) decidiu = 1;
        fclose(f);
      }
      if (decidiu != casos[k2].esperado) {
        fprintf(stderr, "FALHOU: %s -> decidiu=%d, esperava %d\n",
                casos[k2].nome, decidiu, casos[k2].esperado);
        assert(0);
      }
    }
    remove("/tmp/nuvio-posplay-log.txt");
    posplay_fechar(); }
  puts("ok  o painel de filme nao sobe no comeco, e ainda sobe no fim");

  // #115, Owlphibia29: "More like this appears too early — at the start of the
  // movie". The movie's credits marker went through unchecked: an "Opening
  // Credits" chapter at 90 s (or an opening-credits stretch in TheIntroDB)
  // opened the panel at 90 s. The pure rule first.
  { struct { const char *nome; double pos, dur, cred; int esperado; } cf[] = {
      // The defect: marker at the start. Before this, it returned 1.
      { "creditos de abertura aos 90 s, em 95 s",  95.0, 7200.0,   90.0, 0 },
      { "creditos de abertura aos 90 s, em 1 h", 3600.0, 7200.0,   90.0, 0 },
      // A refused marker does not silence the panel: the estimate applies at the end.
      { "marcador recusado, estimativa no fim",  7000.0, 7200.0,   90.0, 1 },
      // A marker in the middle of the movie is not final credits either.
      { "marcador no meio do filme",             3700.0, 7200.0, 3600.0, 0 },
      // Good marker: it decides, and before it nothing comes up (not even the
// estimate).
      { "marcador aceito, antes dele",           6800.0, 7200.0, 6900.0, 0 },
      { "marcador aceito, chegou nele",          6900.0, 7200.0, 6900.0, 1 },
      // Never before the halfway point, even in a short video where floor and
      // window get mixed up.
      { "video de 30 s aos 10 s",                  10.0,   30.0,    0.0, 0 },
      { "video de 30 s aos 16 s",                  16.0,   30.0,    0.0, 1 },
      { "sem duracao",                              0.0,    0.0,    0.0, 0 },
    };
    size_t k4;
    for (k4 = 0; k4 < sizeof cf / sizeof *cf; k4++) {
      int r = posplay_regra_filme(cf[k4].pos, cf[k4].dur, cf[k4].cred);
      if (r != cf[k4].esperado) {
        fprintf(stderr, "FALHOU: %s -> %d, esperava %d\n",
                cf[k4].nome, r, cf[k4].esperado);
        assert(0);
      }
    } }
  puts("ok  #115: marcador de creditos no comeco do filme e recusado");

  // And the PROVISIONAL DURATION: if the pipeline reports 30 s at the first
  // instant, "30 s video at 16 s" above is true for the rule — what holds it
  // back is the stable-duration requirement. A frame with a new duration
  // decides nothing, neither for the movie nor for the series (whose 2 min
  // rule would apply immediately).
  posplay_fechar();
  aquecer(7200.0, 0);
  assert(!quadroFilmeDecide(0.5f, 16.0, 30.0));   // duracao mudou agora
  assert(!quadroFilmeDecide(0.5f, 16.5, 30.0));
  // And the lock is not forever: with the duration still, the end decides.
  posplay_fechar();
  aquecer(30.0, 0);
  assert(quadroFilmeDecide(0.5f, 16.0, 30.0));
  posplay_fechar();
  aquecer(3600.0, 1);
  posplay_atualizar(0.5f, 1000, 16.0, 60.0, 1, 0, 1);   // serie: 60 s provisorios
  assert(!posplay_visivel());
  posplay_fechar();
  puts("ok  #115: duracao que acabou de mudar nao abre painel nenhum");

  // THE NEXT EPISODE CARD, issue #34: "the play next option kicks in
  // before the show has got to the credits". The cause was rule order, not a
  // missing marker: the marker was read and approved, and the 2-minute rule
  // right below it opened the card first on every episode whose credits
  // started less than 120 s from the end — which is most of them.
  { struct { const char *nome; double pos, dur, cred; int esperado; } cs[] = {
      // 22.5 min with credits 60 s from the end. At 110 s from the end the old rule
      // already opened the card; the marker says there is still a minute of
      // episode left.
      { "marcador aceito, ainda antes dele",   1240.0, 1350.0, 1290.0, 0 },
      { "marcador aceito, chegou nele",        1290.0, 1350.0, 1290.0, 1 },
      { "marcador aceito, depois dele",        1330.0, 1350.0, 1290.0, 1 },
      // With no marker at all, the 2-minute rule remains the rule.
      { "sem marcador, dentro dos 2 min",      1240.0, 1350.0,    0.0, 1 },
      { "sem marcador, fora dos 2 min",        1200.0, 1350.0,    0.0, 0 },
      // Absurd marker (credits in the middle of the episode) is REFUSED by the
      // sanity check and must not silence the rule below — otherwise the card
      // would never appear on that episode.
      { "marcador recusado, meio do episodio", 2000.0, 3000.0, 1000.0, 0 },
      { "marcador recusado, fim do episodio",  2900.0, 3000.0, 1000.0, 1 },
      // Duracao invalida: nao decide nada.
      { "sem duracao",                            0.0,    0.0,    0.0, 0 },
    };
    for (size_t k3 = 0; k3 < sizeof cs / sizeof *cs; k3++) {
      int r = player_regra_proximo(cs[k3].pos, cs[k3].dur, cs[k3].cred);
      if (r != cs[k3].esperado) {
        fprintf(stderr, "FALHOU: %s -> %d, esperava %d\n",
                cs[k3].nome, r, cs[k3].esperado);
        assert(0);
      }
    } }
  puts("ok  o cartao de proximo episodio obedece ao marcador de creditos");

  puts("posplay: tudo ok");
  return 0;
}
