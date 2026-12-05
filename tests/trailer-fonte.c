// THE TRAILER SOURCE CHOICE (trailerfonte.c), without network, without screen and
// with BOTH platforms in the same binary: `tizen` is an argument, not an #ifdef,
// so what Samsung would do is proved on the Mac too.
//
// Covers the owner's three decisions of 22/09/2026:
//   - Samsung never asks for a trailer with sound (and OK in full screen does not
//     switch source because of sound);
//   - each value of "Fonte do trailer" tries ONLY its own source;
//   - Automatic keeps today's order, Apple -> IMDb -> YouTube, waiting for Apple
//     to answer before passing the turn.
#include "../src/trailerfonte.h"
#include <stdio.h>
#include <string.h>

// trailerfonte.c reads the setting through this function; here it is a number of the test.
static int ajusteTeste;
int ajustes_trailer_fonte(void) { return ajusteTeste; }

static int falhas;
static void confere(const char *nome, int ok) {
  printf("%s %s\n", ok ? "ok " : "FALHOU", nome);
  if (!ok) falhas++;
}

// All the sources with a trailer and already answered.
static TrailerCandidatos todas(void) {
  TrailerCandidatos c;
  memset(&c, 0, sizeof c);
  c.apple = "https://apple/v.m3u8"; c.appleRespondeu = 1;
  c.imdb = "https://imdb/v.mp4";    c.imdbRespondeu = 1;
  c.youtube = "dQw4w9WgXcQ";        c.youtubeRespondeu = 1;
  return c;
}

static int escolhe(int aj, int tz, const TrailerCandidatos *c, const char **u) {
  int q = -1; const char *x = NULL;
  TrailerDecisao d = trailerfonte_escolher(aj, tz, c, &x, &q);
  if (u) *u = x;
  return d == TRF_ABRE ? q : d == TRF_ESPERA ? -1 : 0;
}

int main(void) {
  int o[3], n, tz;
  TrailerCandidatos c;
  const char *u;

  // --- Som
  confere("Samsung nunca pede com som", trailerfonte_com_som(1) == 0);
  confere("LG continua com som na tela cheia", trailerfonte_com_som(0) == 1);

  // --- Automatic: today's order, filtered by what the TV plays
  n = trailerfonte_ordem(TRF_AUTO, 0, o);
  confere("LG automatico: Apple -> IMDb", n == 2 && o[0] == TRF_APPLE && o[1] == TRF_IMDB);
  n = trailerfonte_ordem(TRF_AUTO, 1, o);
  confere("Samsung automatico: Apple -> YouTube", n == 2 && o[0] == TRF_APPLE && o[1] == TRF_YOUTUBE);
  n = trailerfonte_ordem(99, 1, o);
  confere("valor desconhecido le como automatico", n == 2 && o[0] == TRF_APPLE);

  for (tz = 0; tz <= 1; tz++) {
    char nome[120];
    c = todas();
    snprintf(nome, sizeof nome, "%s automatico: Apple primeiro com todas", tz ? "Samsung" : "LG");
    confere(nome, escolhe(TRF_AUTO, tz, &c, &u) == TRF_APPLE && !strcmp(u, c.apple));

    // Apple has not answered yet: the next one does NOT win by arriving first.
    c = todas(); c.apple = NULL; c.appleRespondeu = 0;
    snprintf(nome, sizeof nome, "%s automatico: espera a Apple responder", tz ? "Samsung" : "LG");
    confere(nome, escolhe(TRF_AUTO, tz, &c, NULL) == -1);

    // Apple answered with no trailer: the platform's next one gets the turn.
    c.appleRespondeu = 1;
    snprintf(nome, sizeof nome, "%s automatico: Apple vazia cede a vez", tz ? "Samsung" : "LG");
    confere(nome, escolhe(TRF_AUTO, tz, &c, &u) == (tz ? TRF_YOUTUBE : TRF_IMDB));

    // Apple gave an error on the element: same thing, without reopening the same URL.
    c = todas(); c.appleFalhou = 1;
    snprintf(nome, sizeof nome, "%s automatico: Apple com erro cede a vez", tz ? "Samsung" : "LG");
    confere(nome, escolhe(TRF_AUTO, tz, &c, &u) == (tz ? TRF_YOUTUBE : TRF_IMDB));
    snprintf(nome, sizeof nome, "%s automatico: depois da Apple vem a proxima", tz ? "Samsung" : "LG");
    confere(nome, trailerfonte_depois(TRF_AUTO, tz, TRF_APPLE) == (tz ? TRF_YOUTUBE : TRF_IMDB));

    // Nobody has one: no trailer (and it does not wait forever).
    memset(&c, 0, sizeof c);
    c.appleRespondeu = c.imdbRespondeu = c.youtubeRespondeu = 1;
    snprintf(nome, sizeof nome, "%s automatico: ninguem tem, sem trailer", tz ? "Samsung" : "LG");
    confere(nome, escolhe(TRF_AUTO, tz, &c, NULL) == 0);

    // --- Fixed source: ONLY it
    c = todas();
    snprintf(nome, sizeof nome, "%s Apple fixa: abre Apple", tz ? "Samsung" : "LG");
    confere(nome, escolhe(TRF_APPLE, tz, &c, &u) == TRF_APPLE);
    c.apple = NULL;
    snprintf(nome, sizeof nome, "%s Apple fixa sem Apple: sem trailer, nada de reserva", tz ? "Samsung" : "LG");
    confere(nome, escolhe(TRF_APPLE, tz, &c, NULL) == 0);
    c = todas(); c.appleFalhou = 1;
    snprintf(nome, sizeof nome, "%s Apple fixa com erro: sem proxima", tz ? "Samsung" : "LG");
    confere(nome, escolhe(TRF_APPLE, tz, &c, NULL) == 0 && trailerfonte_depois(TRF_APPLE, tz, TRF_APPLE) == 0);

    c = todas();
    snprintf(nome, sizeof nome, "%s IMDb fixo: %s", tz ? "Samsung" : "LG", tz ? "nao toca nesta TV" : "abre IMDb, pula a Apple");
    confere(nome, escolhe(TRF_IMDB, tz, &c, &u) == (tz ? 0 : TRF_IMDB));
    c.appleRespondeu = 0; c.apple = NULL;
    snprintf(nome, sizeof nome, "%s IMDb fixo nao espera a Apple", tz ? "Samsung" : "LG");
    confere(nome, escolhe(TRF_IMDB, tz, &c, NULL) == (tz ? 0 : TRF_IMDB));

    c = todas();
    snprintf(nome, sizeof nome, "%s YouTube fixo: %s", tz ? "Samsung" : "LG", tz ? "abre YouTube, pula a Apple" : "nao toca nesta TV");
    confere(nome, escolhe(TRF_YOUTUBE, tz, &c, &u) == (tz ? TRF_YOUTUBE : 0));
    if (tz) confere("Samsung YouTube fixo entrega o id", !strcmp(u, "dQw4w9WgXcQ"));
    c.youtube = NULL; c.youtubeRespondeu = 0;
    snprintf(nome, sizeof nome, "%s YouTube fixo ainda sem lista: %s", tz ? "Samsung" : "LG", tz ? "espera" : "sem trailer");
    confere(nome, escolhe(TRF_YOUTUBE, tz, &c, NULL) == (tz ? -1 : 0));

    for (n = TRF_APPLE; n <= TRF_YOUTUBE; n++) {
      int k = trailerfonte_ordem(n, tz, o);
      snprintf(nome, sizeof nome, "%s ajuste %d: no maximo uma fonte, e a dele", tz ? "Samsung" : "LG", n);
      confere(nome, k <= 1 && (k == 0 || o[0] == n));
    }
  }

  // --- Samsung WITH the recommendations service (#136): IMDb now exists
  // there, between Apple and YouTube — all in the app's <video> before the iframe.
  confere("sem NV_REC_URL no teste, IMDb fora da Samsung", trailerfonte_imdb_tizen() == 0);
  trailerfonte_definir_imdb_tizen(1);
  n = trailerfonte_ordem(TRF_AUTO, 1, o);
  confere("Samsung com servico: Apple -> IMDb -> YouTube",
          n == 3 && o[0] == TRF_APPLE && o[1] == TRF_IMDB && o[2] == TRF_YOUTUBE);
  n = trailerfonte_ordem(TRF_AUTO, 0, o);
  confere("LG nao muda: Apple -> IMDb", n == 2 && o[0] == TRF_APPLE && o[1] == TRF_IMDB);
  c = todas(); c.apple = NULL;
  confere("Samsung com servico: sem Apple, IMDb antes do YouTube", escolhe(TRF_AUTO, 1, &c, &u) == TRF_IMDB && !strcmp(u, c.imdb));
  c = todas(); c.appleFalhou = 1;
  confere("Samsung com servico: Apple com erro cede ao IMDb", escolhe(TRF_AUTO, 1, &c, &u) == TRF_IMDB);
  c = todas(); c.apple = NULL; c.imdb = NULL;
  confere("Samsung com servico: sem Apple e sem IMDb, YouTube", escolhe(TRF_AUTO, 1, &c, &u) == TRF_YOUTUBE);
  c = todas(); c.apple = NULL; c.imdb = NULL; c.imdbRespondeu = 0;
  confere("Samsung com servico: IMDb ainda sem resposta segura o YouTube", escolhe(TRF_AUTO, 1, &c, NULL) == -1);
  confere("Samsung com servico: depois da Apple o IMDb, depois do IMDb o YouTube",
          trailerfonte_depois(TRF_AUTO, 1, TRF_APPLE) == TRF_IMDB &&
          trailerfonte_depois(TRF_AUTO, 1, TRF_IMDB) == TRF_YOUTUBE &&
          trailerfonte_depois(TRF_AUTO, 1, TRF_YOUTUBE) == 0);
  c = todas();
  confere("Samsung com servico: IMDb fixo toca", escolhe(TRF_IMDB, 1, &c, &u) == TRF_IMDB);
  trailerfonte_definir_imdb_tizen(0);

  // Build shortcut: reads the stored setting.
  ajusteTeste = TRF_YOUTUBE;
  confere("trailerfonte_ajuste le o ajuste", trailerfonte_ajuste() == TRF_YOUTUBE);

  puts(falhas ? "trailer-fonte: FALHOU" : "trailer-fonte: tudo ok");
  return falhas ? 1 : 0;
}
