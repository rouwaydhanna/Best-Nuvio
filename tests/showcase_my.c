// Discover "My services" (src/showcase.c). Run by tests/showcase_my.sh.
#include "../src/showcase.c"

static int failures = 0;
#define CHECK(c, ...) do { if (!(c)) { failures++; printf("FAILED: " __VA_ARGS__); printf("\n"); } } while (0)

static void keycode(Uint32 kind, SDL_Keycode k) {
  SDL_Event e;
  memset(&e, 0, sizeof e);
  e.type = kind; e.key.keysym.sym = k;
  showcase_event(&e);
}

int main(void) {
  const char *dir = getenv("NUVIO_DADOS");
  data_start(".");
  if (!dir || strcmp(data_dir(), dir)) { printf("FAILED: NUVIO_DADOS\n"); return 1; }
  desc_tmdb_set("0123456789abcdef0123456789abcdef");
  data_write(VT_MY_FILE, "8,1899");

  pthread_mutex_lock(&lock);
  readRegion();
  buildMain();
  pthread_mutex_unlock(&lock);
  CHECK(!strcmp(region, "SE"), "region SE");
  CHECK(nMy == 2 && my[0] == 8 && my[1] == 1899, "read 2 services");
  CHECK(rowNewF == 3 && rowNewS == 4, "rows after services: %d %d", rowNewF, rowNewS);
  { const char *u = page2[0].row_i[rowNewF].url;
    CHECK(strstr(u, "/discover/movie?") && strstr(u, "with_watch_providers=8%7C1899") &&
            strstr(u, "watch_region=SE") && strstr(u, "with_release_type=4") &&
            strstr(u, "with_watch_monetization_types=flatrate"), "movie url: %s", u);
    u = page2[0].row_i[rowNewS].url;
    CHECK(strstr(u, "/discover/tv?") && strstr(u, "air_date.gte=") &&
            strstr(u, "with_watch_providers=8%7C1899"), "tv url: %s", u); }

  // Services row with two tiles, focus on Netflix (8).
  { VRow *f = &page2[0].row_i[2];
    CHECK(f->kind == ROW_SERVICES, "row 2 is services");
    f->it = calloc(2, sizeof *f->it); f->n = 2; f->state = E_READY;
    f->it[0].tmdb = 8; snprintf(f->it[0].title_text, sizeof f->it[0].title_text, "Netflix");
    f->it[1].tmdb = 337; snprintf(f->it[1].title_text, sizeof f->it[1].title_text, "Disney+");
    page2[0].line = 2; f->col = 0; }

  // Short press: opens the service page, marks nothing.
  keycode(SDL_KEYDOWN, SDLK_RETURN);
  CHECK(level == 0, "nothing on keydown");
  keycode(SDL_KEYUP, SDLK_RETURN);
  CHECK(level == 1 && !strcmp(page2[1].title_text, "Netflix"), "short press opens Netflix page");
  CHECK(nMy == 2, "short press marks nothing");
  go_back();

  // Hold on Disney+: marked, no page.
  page2[0].row_i[2].col = 1;
  keycode(SDL_KEYDOWN, SDLK_RETURN);
  showcase_update(0.016f, okSince + NV_HOLD_MS + 10);
  keycode(SDL_KEYUP, SDLK_RETURN);
  CHECK(level == 0, "hold does not open the page");
  CHECK(nMy == 3 && ehMy(337), "hold marks Disney+");
  CHECK(strstr(page2[0].row_i[rowNewF].url, "8%7C1899%7C337") != NULL, "rows re-pointed: %s", page2[0].row_i[rowNewF].url);
  { char *t = data_read(VT_MY_FILE);
    CHECK(t && !strcmp(t, "8,1899,337"), "saved: %s", t ? t : "(none)"); free(t); }

  // Hold Netflix to unmark; then unmark all -> rows hidden.
  page2[0].row_i[2].col = 0;
  keycode(SDL_KEYDOWN, SDLK_RETURN);
  showcase_update(0.016f, okSince + NV_HOLD_MS + 10);
  keycode(SDL_KEYUP, SDLK_RETURN);
  CHECK(!ehMy(8) && nMy == 2, "hold again unmarks Netflix");
  nMy = 0;
  pthread_mutex_lock(&lock); pointNew(); pthread_mutex_unlock(&lock);
  CHECK(!rowVisible(&page2[0].row_i[rowNewF]) && !rowVisible(&page2[0].row_i[rowNewS]), "no services: rows hidden");

  if (failures) printf("%d failure(s)\n", failures);
  else printf("vitrine_meus: ok\n");
  /* The showcase worker is still running on a detached thread; a normal exit
     tears down the libraries under it and crashes now and then. */
  fflush(stdout);
  _exit(failures ? 1 : 0);
}
