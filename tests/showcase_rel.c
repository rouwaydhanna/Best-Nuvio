// Discover relevance (src/showcase.c). Run by tests/showcase_rel.sh.
#include "../src/showcase.c"

static int failures = 0;
#define CHECK(c, ...) do { if (!(c)) { failures++; printf("FAILED: " __VA_ARGS__); printf("\n"); } } while (0)

static int count(void) {
  char url[80];
  snprintf(url, sizeof url, "http://127.0.0.1:%s/count", getenv("VT_PORTA"));
  char *c = net_download(url, 5);
  int n = c ? (int)js_num(c, NULL, "ids", -1) : -1;
  free(c);
  return n;
}

static void item(VItem *v, long id, const char *kind) {
  memset(v, 0, sizeof *v);
  v->tmdb = id;
  snprintf(v->kind, sizeof v->kind, "%s", kind);
  snprintf(v->id, sizeof v->id, "tmdb:%ld", id);
  snprintf(v->title_text, sizeof v->title_text, "T%ld", id);
}

int main(void) {
  const char *dir = getenv("NUVIO_DADOS");
  data_start(".");
  if (!dir || strcmp(data_dir(), dir)) { printf("FAILED: NUVIO_DADOS\n"); return 1; }
  desc_tmdb_set("0123456789abcdef0123456789abcdef");

  // 1. IMDb ids: asked once, in parallel, kept on disk; "no imdb" remembered.
  VItem v[12];
  for (int i = 0; i < 11; i++) item(&v[i], 100 + i, i % 2 ? "series" : "movie");
  item(&v[11], 404, "movie");
  showcase_resolve(v, 12);
  CHECK(!strcmp(v[0].imdb, "tt100") && !strcmp(v[5].imdb, "tt105"), "resolved: %s %s", v[0].imdb, v[5].imdb);
  CHECK(v[11].imdb[0] == 0, "no imdb stays empty: %s", v[11].imdb);
  CHECK(count() == 12, "12 asked: %d", count());
  { char *t = data_read(VT_MAP_FILE);
    CHECK(t && strstr(t, "s 101 tt101") && strstr(t, "m 404 -"), "saved: %s", t ? t : "(null)");
    free(t); }
  // A fresh run reads the file and asks nothing.
  pthread_mutex_lock(&mapLock); nMap = 0; mapRead = 0; pthread_mutex_unlock(&mapLock);
  for (int i = 0; i < 12; i++) v[i].imdb[0] = 0;
  showcase_resolve(v, 12);
  CHECK(!strcmp(v[3].imdb, "tt103") && count() == 12, "from disk: %s, asked %d", v[3].imdb, count());
  { CatItem ci; howItem(&v[3], &ci);
    CHECK(!strcmp(ci.imdb, "tt103") && ci.tmdb == 103, "card id %s", ci.imdb); }

  // 2. Top picks: 11 is recommended by all three seeds, 10 by two (ranks 1, 3),
  // seed 2 never comes back.
  nSeeds = 3; seedsWhen = time(NULL);
  seeds[0] = (Seed){1, 0, "Seed One"};
  seeds[1] = (Seed){2, 0, "Seed Two"};
  seeds[2] = (Seed){3, 1, "Seed Show"};
  VItem *e = NULL;
  int n = choices(&e);
  CHECK(n == 5, "picks: %d", n);
  if (n == 5) {
    CHECK(e[0].tmdb == 11 && e[1].tmdb == 10, "order: %ld %ld", e[0].tmdb, e[1].tmdb);
    for (int i = 0; i < n; i++) CHECK(e[i].tmdb != 2, "seed came back");
  }
  free(e);

  // 3. Because you watched: latest movie seed, latest show seed.
  char ttl[96] = "";
  n = because(0, &e, ttl, sizeof ttl);
  CHECK(n == 4 && strstr(ttl, "Seed One"), "because movie: %d %s", n, ttl);
  free(e);
  n = because(1, &e, ttl, sizeof ttl);
  CHECK(n == 2 && strstr(ttl, "Seed Show"), "because show: %d %s", n, ttl);
  free(e);

  // 4. Adopting a row drops watched titles (not in the Top 10).
  pthread_mutex_lock(&lock);
  page2[0].n = 2; level = 0;
  for (int k = 0; k < 2; k++) {
    VRow *f = &page2[0].row_i[k];
    memset(f, 0, sizeof *f);
    f->kind = ROW_POSTER; f->state = E_LOADING; f->top = k == 1;
    f->pend = calloc(VT_ITEMS, sizeof(VItem)); f->pendN = 3; f->pendReady = 1;
    for (int i = 0; i < 3; i++) { item(&f->pend[i], 200 + i, "movie");
                                  snprintf(f->pend[i].imdb, 16, "tt%d", 200 + i); }
  }
  pthread_mutex_unlock(&lock);
  cat_history_set_id("tt201", "movie", 1);
  showcase_update(0.016f, 1000);
  CHECK(page2[0].row_i[0].n == 2 && page2[0].row_i[0].it[1].tmdb == 202, "watched dropped: n=%d", page2[0].row_i[0].n);
  CHECK(page2[0].row_i[1].n == 3, "top 10 keeps it: n=%d", page2[0].row_i[1].n);

  // 5. What the browsing page says about a title: compact, as TMDB sends it, and spaced.
  { ShowcaseDetails d;
    static const char *film =
      "{\"genres\":[{\"id\":18,\"name\":\"Drama\"},{\"id\":53,\"name\":\"Thriller\"}],\"runtime\":124,\"tagline\":\"Go.\","
      "\"credits\":{\"cast\":[{\"name\":\"A One\"},{\"name\":\"B Two\"}],\"crew\":[{\"name\":\"No\"}]},"
      "\"release_dates\":{\"results\":[{\"iso_3166_1\":\"US\",\"release_dates\":[{\"certification\":\"\"},{\"certification\":\"R\"}]},"
      "{\"iso_3166_1\":\"CA\",\"release_dates\":[{\"certification\":\"14A\"}]}]},"
      "\"watch/providers\":{\"results\":{\"CA\":{\"flatrate\":[{\"provider_id\":8,\"provider_name\":\"Netflix\",\"logo_path\":\"/n.jpg\"},"
      "{\"provider_id\":9,\"provider_name\":\"Netflix Standard with Ads\"}],\"rent\":[{\"provider_id\":3,\"provider_name\":\"Shop\"}]},"
      "\"US\":{\"rent\":[{\"provider_id\":3,\"provider_name\":\"Shop\"}]}}}}";
    CHECK(showcase_details_read(film, 0, "CA", &d) && d.minutes == 124 && !strcmp(d.age, "R"), "details: %d %s", d.minutes, d.age);
    CHECK(!strcmp(d.genres, "Drama, Thriller") && !strcmp(d.cast, "A One, B Two"), "lists: %s / %s", d.genres, d.cast);
    CHECK(d.nServices == 1 && !strcmp(d.service[0], "Netflix") && strstr(d.logo[0], "/n.jpg"), "services: %d %s", d.nServices, d.service[0]);
    CHECK(showcase_details_read(film, 0, "US", &d) && !strcmp(d.age, "R") && d.nServices == 0, "only for rent there: %d", d.nServices);
    CHECK(showcase_details_read("{\"release_dates\":{\"results\":[{\"iso_3166_1\":\"DE\",\"release_dates\":[{\"certification\":\"16\"}]},"
      "{\"iso_3166_1\":\"SE\",\"release_dates\":[{\"certification\":\"11\"}]}]}}", 0, "SE", &d) && !strcmp(d.age, "11"), "no American age, the country's own: %s", d.age);
    CHECK(showcase_details_read("{\"number_of_seasons\": 3, \"credits\": {\"cast\": [{\"name\": \"C\"}]},"
                                " \"content_ratings\": {\"results\": [{\"iso_3166_1\": \"US\", \"rating\": \"TV-MA\"}]}}", 1, "US", &d) &&
          d.seasons == 3 && !strcmp(d.cast, "C") && !strcmp(d.age, "TV-MA"), "a show: %d %s %s", d.seasons, d.cast, d.age);
    CHECK(!showcase_details_read("", 0, "US", &d) && !showcase_details_read(NULL, 0, "US", &d), "nothing is not details"); }

  // 6. Its rows: the picks and the "because" of one kind only, with their reason.
  { ShowcaseItem *w = NULL;
    ShowcaseFeed q = { FEED_BECAUSE, 0, 0, -1, 0, 1 };
    n = showcase_feed(&q, &w);
    CHECK(n > 0 && !strcmp(w[0].because, "Seed One"), "because: %d %s", n, n > 0 ? w[0].because : "");
    free(w); w = NULL;
    q.kind = 2;                          // the latest SHOW watched
    n = showcase_feed(&q, &w);
    CHECK(n > 0 && !strcmp(w[0].because, "Seed Show"), "because, shows: %d %s", n, n > 0 ? w[0].because : "");
    free(w); w = NULL;
    q.arg = 1;
    CHECK(showcase_feed(&q, &w) == 0 && !w, "there is no second show");
    q = (ShowcaseFeed){ FEED_PICKS, 0, 0, -1, 0, 2 };
    CHECK(showcase_feed(&q, &w) == 0 && !w, "the picks are one page"); }

  printf(failures ? "%d failure(s)\n" : "ok\n", failures);
  fflush(stdout);
  _exit(failures ? 1 : 0);
}
