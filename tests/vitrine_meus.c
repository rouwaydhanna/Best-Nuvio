// Discover "My services" (src/vitrine.c). Run by tests/vitrine_meus.sh.
#include "../src/vitrine.c"

static int falhas = 0;
#define CONFERE(c, ...) do { if (!(c)) { falhas++; printf("FALHA: " __VA_ARGS__); printf("\n"); } } while (0)

static void tecla(Uint32 tipo, SDL_Keycode k) {
  SDL_Event e;
  memset(&e, 0, sizeof e);
  e.type = tipo; e.key.keysym.sym = k;
  vitrine_evento(&e);
}

int main(void) {
  const char *dir = getenv("NUVIO_DADOS");
  dados_iniciar(".");
  if (!dir || strcmp(dados_dir(), dir)) { printf("FALHA: NUVIO_DADOS\n"); return 1; }
  desc_tmdb_definir("0123456789abcdef0123456789abcdef");
  dados_gravar(VT_MEUS_ARQ, "8,1899");

  pthread_mutex_lock(&trava);
  lerRegiao();
  montarPrincipal();
  pthread_mutex_unlock(&trava);
  CONFERE(!strcmp(regiao, "SE"), "region SE");
  CONFERE(nMeus == 2 && meus[0] == 8 && meus[1] == 1899, "read 2 services");
  CONFERE(filNovosF == 3 && filNovosS == 4, "rows after services: %d %d", filNovosF, filNovosS);
  { const char *u = pag[0].fil[filNovosF].url;
    CONFERE(strstr(u, "/discover/movie?") && strstr(u, "with_watch_providers=8%7C1899") &&
            strstr(u, "watch_region=SE") && strstr(u, "with_release_type=4") &&
            strstr(u, "with_watch_monetization_types=flatrate"), "movie url: %s", u);
    u = pag[0].fil[filNovosS].url;
    CONFERE(strstr(u, "/discover/tv?") && strstr(u, "air_date.gte=") &&
            strstr(u, "with_watch_providers=8%7C1899"), "tv url: %s", u); }

  // Services row with two tiles, focus on Netflix (8).
  { VFil *f = &pag[0].fil[2];
    CONFERE(f->tipo == FIL_SERVICOS, "row 2 is services");
    f->it = calloc(2, sizeof *f->it); f->n = 2; f->estado = E_PRONTO;
    f->it[0].tmdb = 8; snprintf(f->it[0].titulo, sizeof f->it[0].titulo, "Netflix");
    f->it[1].tmdb = 337; snprintf(f->it[1].titulo, sizeof f->it[1].titulo, "Disney+");
    pag[0].linha = 2; f->col = 0; }

  // Short press: opens the service page, marks nothing.
  tecla(SDL_KEYDOWN, SDLK_RETURN);
  CONFERE(nivel == 0, "nothing on keydown");
  tecla(SDL_KEYUP, SDLK_RETURN);
  CONFERE(nivel == 1 && !strcmp(pag[1].titulo, "Netflix"), "short press opens Netflix page");
  CONFERE(nMeus == 2, "short press marks nothing");
  voltar();

  // Hold on Disney+: marked, no page.
  pag[0].fil[2].col = 1;
  tecla(SDL_KEYDOWN, SDLK_RETURN);
  vitrine_atualizar(0.016f, okDesde + NV_HOLD_MS + 10);
  tecla(SDL_KEYUP, SDLK_RETURN);
  CONFERE(nivel == 0, "hold does not open the page");
  CONFERE(nMeus == 3 && ehMeu(337), "hold marks Disney+");
  CONFERE(strstr(pag[0].fil[filNovosF].url, "8%7C1899%7C337") != NULL, "rows re-pointed: %s", pag[0].fil[filNovosF].url);
  { char *t = dados_ler(VT_MEUS_ARQ);
    CONFERE(t && !strcmp(t, "8,1899,337"), "saved: %s", t ? t : "(none)"); free(t); }

  // Hold Netflix to unmark; then unmark all -> rows hidden.
  pag[0].fil[2].col = 0;
  tecla(SDL_KEYDOWN, SDLK_RETURN);
  vitrine_atualizar(0.016f, okDesde + NV_HOLD_MS + 10);
  tecla(SDL_KEYUP, SDLK_RETURN);
  CONFERE(!ehMeu(8) && nMeus == 2, "hold again unmarks Netflix");
  nMeus = 0;
  pthread_mutex_lock(&trava); apontarNovos(); pthread_mutex_unlock(&trava);
  CONFERE(!filVisivel(&pag[0].fil[filNovosF]) && !filVisivel(&pag[0].fil[filNovosS]), "no services: rows hidden");

  if (falhas) { printf("%d falha(s)\n", falhas); return 1; }
  printf("vitrine_meus: ok\n");
  return 0;
}
