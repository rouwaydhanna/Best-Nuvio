// Art fallback via TMDB when metahub fails. No network: net_download and
// desc_key_tmdb are doubles, and the test only looks at what art_fallback_url does
// with the URL and with the /find response.
#include "art_fallback.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>

static const char *key2 = "CHAVE";
static const char *reply = NULL;      // resposta do /find
static const char *replyEp = NULL;    // resposta do /tv/.../episode/...
static int repliesCollision;
static char lastUrl[400];
static int requests;
const char *desc_key_tmdb(void) { return key2; }
const char *desc_key_tmdb_fallback(void) { return key2; }
// ONE PIECE (tt0388629 / TMDB 37854): real responses from 23/09/2026,
// reduced to the fields the fallback reads (tests/fixtures/onepiece). TMDB
// splits the seasons differently and numbers by absolute; /episode/ of
// any Cinemeta season >= 2 answers 404, as on the TV.
static int modeOP, requestsOP, requestsSeasonOP;
static char *readFile(const char *path_str) {
  FILE *f = fopen(path_str, "rb");
  long n;
  char *b;
  if (!f) return NULL;
  fseek(f, 0, SEEK_END); n = ftell(f); fseek(f, 0, SEEK_SET);
  b = malloc((size_t)n + 1);
  if (b && fread(b, 1, (size_t)n, f) != (size_t)n) { free(b); b = NULL; }
  if (b) b[n] = 0;
  fclose(f);
  return b;
}
static char *replyOP(const char *url) {
  char cam[200];
  int t;
  requestsOP++;
  if (strstr(url, "/find/tt0388629")) return strdup("{\"movie_results\":[],\"tv_results\":[{\"id\":37854}]}");
  if (strstr(url, "/find/")) return strdup("{\"movie_results\":[],\"tv_results\":[{\"id\":555}]}");
  if (strstr(url, "/episode/")) return NULL;                     // 404
  if (sscanf(url, "https://api.themoviedb.org/3/tv/37854/season/%d?", &t) == 1) {
    requestsSeasonOP++;
    snprintf(cam, sizeof cam, "tests/fixtures/onepiece/tmdb_tv_37854_s%d.json", t);
    return readFile(cam);
  }
  if (strstr(url, "/3/tv/37854?")) return readFile("tests/fixtures/onepiece/tmdb_tv_37854.json");
  return NULL;
}

char *net_download(const char *url, int seconds) {
  (void)seconds;
  if (modeOP) return replyOP(url);
  requests++;
  snprintf(lastUrl, sizeof lastUrl, "%s", url);
  if (strstr(url, "/season/")) return replyEp ? strdup(replyEp) : NULL;
  if (repliesCollision) {
    if (strstr(url, "/find/tt0111161"))
      return strdup("{\"movie_results\":[{\"poster_path\":\"/one.jpg\",\"backdrop_path\":\"/one-bg.jpg\"}],\"tv_results\":[]}");
    if (strstr(url, "/find/tt0903747"))
      return strdup("{\"movie_results\":[{\"poster_path\":\"/two.jpg\",\"backdrop_path\":\"/two-bg.jpg\"}],\"tv_results\":[]}");
  }
  return reply ? strdup(reply) : NULL;
}

// With an HTTP code: body = 200, no body = 404 (the double does not simulate a network
// drop here; `netFellSt` does that).
static int netFellSt;
char *net_download_st(const char *url, int seconds, const char *const *cab, int *st) {
  char *r;
  (void)cab;
  if (netFellSt) { if (st) *st = 0; return NULL; }
  r = net_download(url, seconds);
  if (st) *st = r ? 200 : 404;
  return r;
}

// Trakt: public key and search by id are doubles, like the /find above.
static const char *replyTrakt = NULL;
static int hasKeyTrakt = 1;
static char lastUrlTrakt[300];
static int requestsTrakt;
int trakt_headers_public(const char **cab, char *k, size_t nK) {
  if (!hasKeyTrakt) return 0;
  snprintf(k, nK, "trakt-api-key: X");
  cab[0] = "trakt-api-version: 2"; cab[1] = k; cab[2] = NULL;
  return 1;
}
char *net_download_with(const char *url, int seconds, const char *const *cab) {
  (void)seconds; (void)cab;
  requestsTrakt++;
  snprintf(lastUrlTrakt, sizeof lastUrlTrakt, "%s", url);
  return replyTrakt ? strdup(replyTrakt) : NULL;
}

// AniList is POST (GraphQL). Double like the others.
static const char *replyPost = NULL;
static char lastBodyPost[600];
char *net_post(const char *url, int seconds, const char *const *cab, const char *body_text) {
  (void)url; (void)seconds; (void)cab;
  snprintf(lastBodyPost, sizeof lastBodyPost, "%s", body_text ? body_text : "");
  return replyPost ? strdup(replyPost) : NULL;
}

// Apple: main registers trailer_apple_art; here a double that counts.
static char appleTitle[200];
static int appleYear, appleSeries, appleCalls;
static int appleDouble(const char *imdb, const char *title_text, int year, int series2, char *m, size_t n) {
  (void)imdb;
  appleCalls++;
  snprintf(appleTitle, sizeof appleTitle, "%s", title_text);
  appleYear = year; appleSeries = series2;
  snprintf(m, n, "https://is1-ssl.mzstatic.com/image/thumb/X/{w}x{h}.{f}");
  return 1;
}

static int failures = 0;
#define OK(cond, msg) do { if (!(cond)) { printf("FAILED: %s\n", msg); failures++; } } while (0)

static unsigned long long nowFake;
static unsigned long long clockFake(void) { return nowFake; }

static void *resolveEmThread(void *arg) {
  char s[400], url[96];
  int i, *errors = arg;
  for (i = 0; i < 2000; i++) {
    snprintf(url, sizeof url, "https://nuvio.invalid/arte/tmdb/w1280/tt%07d", i % 300);
    if (art_source_resolve(url, s, sizeof s) != 1 || strncmp(s, "https://image.tmdb.org/t/p/w1280/", 33)) (*errors)++;
  }
  return NULL;
}

static unsigned fixture_slot(const char *s) {
  unsigned h = 2166136261u;
  for (; *s; s++) { h ^= (unsigned char)*s; h *= 16777619u; }
  return h % 4096u;
}

int main(void) {
  char s[400];
  // Movie: w342 poster from movie_results.
  reply = "{\"movie_results\":[{\"id\":278,\"poster_path\":\"/abc.jpg\",\"backdrop_path\":\"/fundo.jpg\"}],\"tv_results\":[]}";
  OK(art_fallback_url("https://images.metahub.space/poster/medium/tt0111161/img", s, sizeof s) == 1, "poster de filme");
  OK(!strcmp(s, "https://image.tmdb.org/t/p/w342/abc.jpg"), "url do poster");
  OK(strstr(lastUrl, "/3/find/tt0111161?api_key=CHAVE&external_source=imdb_id") != NULL, "url do /find");
  OK(art_fallback_url("https://images.metahub.space/background/medium/tt0111161/img", s, sizeof s) == 1, "fundo de filme");
  OK(!strcmp(s, "https://image.tmdb.org/t/p/w1280/fundo.jpg"), "url do fundo");
  // Series: movie_results empty, falls back to tv_results.
  reply = "{\"movie_results\":[],\"tv_results\":[{\"id\":1396,\"poster_path\":\"/bb.jpg\"}]}";
  OK(art_fallback_url("https://images.metahub.space/poster/small/tt0903747/img", s, sizeof s) == 1, "poster de serie");
  OK(!strcmp(s, "https://image.tmdb.org/t/p/w342/bb.jpg"), "url do poster de serie");
  // No image on TMDB (null) -> 0.
  reply = "{\"movie_results\":[{\"id\":1,\"poster_path\":null}],\"tv_results\":[]}";
  OK(art_fallback_url("https://images.metahub.space/poster/medium/tt0000001/img", s, sizeof s) == 0, "poster nulo");
  // Titulo desconhecido -> 0.
  reply = "{\"movie_results\":[],\"tv_results\":[]}";
  OK(art_fallback_url("https://images.metahub.space/poster/medium/tt9999999/img", s, sizeof s) == 0, "desconhecido");
  // Logo has no fallback; another host is not metahub; without a key, nothing.
  reply = "{\"movie_results\":[{\"poster_path\":\"/x.jpg\"}]}";
  lastUrl[0] = 0;
  OK(art_fallback_url("https://images.metahub.space/logo/medium/tt0111161/img", s, sizeof s) == 0, "logo");
  OK(art_fallback_url("https://image.tmdb.org/t/p/w342/abc.jpg", s, sizeof s) == 0, "outro host");
  OK(art_fallback_url("https://images.metahub.space/poster/medium/12345/img", s, sizeof s) == 0, "id without tt");
  OK(lastUrl[0] == 0, "no request made in the refused cases");
  // Two distinct URLs with the same initial slot exercise the real probing.
  // Each IMDb has a different response; this way the test detects both overwrite
  // and a read that trusts only the hash.
  {
    const char *urlA = "https://addon/poster/129.jpg";
    const char *urlB = "https://addon/background/144.jpg";
    repliesCollision = 1;
    OK(fixture_slot(urlA) == fixture_slot(urlB), "fixtures de colisao compartilham slot");
    OK(art_fallback_register(urlA, "tt0111161", 1) == 1, "registra primeira colisao");
    OK(art_fallback_register(urlB, "tt0903747", 0) == 1, "registra segunda colisao");
    requests = 0;
    OK(art_fallback_url(urlA, s, sizeof s) == 1 &&
       !strcmp(s, "https://image.tmdb.org/t/p/w342/one.jpg"),
       "primeira URL colidida conserva seu IMDb");
    OK(art_fallback_url(urlB, s, sizeof s) == 1 &&
       !strcmp(s, "https://image.tmdb.org/t/p/w1280/two-bg.jpg"),
       "segunda URL colidida conserva seu IMDb");
    OK(requests == 2, "each colliding URL queries its own IMDb");
    OK(art_fallback_register(urlA, "tt0111161", 0) == 1, "re-registering the same URL updates the type");
    OK(art_fallback_url(urlA, s, sizeof s) == 1 &&
       !strcmp(s, "https://image.tmdb.org/t/p/w1280/one-bg.jpg"),
       "re-registering doesn't create an entry or lose the key");
    // An unregistered URL still gets no lookup: this is a real negative,
    // not a second half of the collision.
    requests = 0; lastUrl[0] = 0;
    OK(art_fallback_url("https://addon/not-registered.jpg", s, sizeof s) == 0,
       "unregistered URL gets no fallback");
    OK(requests == 0 && lastUrl[0] == 0, "negative doesn't query TMDB");
    repliesCollision = 0;
  }
  lastUrl[0] = 0;
  key2 = "";
  OK(art_fallback_url("https://images.metahub.space/poster/medium/tt0111161/img", s, sizeof s) == 0, "sem chave");
  OK(lastUrl[0] == 0, "no key, no request");
  // Network failed -> 0.
  key2 = "CHAVE"; reply = NULL;
  OK(art_fallback_url("https://images.metahub.space/poster/medium/tt0111161/img", s, sizeof s) == 0, "rede falhou");
  // Episode still: /find gives the series id, /tv/<id>/season/<s>/episode/<e> gives the still.
  reply = "{\"movie_results\":[],\"tv_results\":[{\"id\":1396,\"poster_path\":\"/bb.jpg\"}]}";
  replyEp = "{\"air_date\":\"2008-01-20\",\"name\":\"Pilot\",\"still_path\":\"/pilot.jpg\",\"guest_stars\":[{\"name\":\"x\"}]}";
  requests = 0;
  OK(art_fallback_url("https://episodes.metahub.space/tt0903747/1/1/w780.jpg", s, sizeof s) == 1, "still");
  OK(!strcmp(s, "https://image.tmdb.org/t/p/original/pilot.jpg"), "url do still");
  OK(requests == 2, "still custa duas viagens");
  OK(strstr(lastUrl, "/3/tv/1396/season/1/episode/1?api_key=CHAVE") != NULL, "url do episodio");
  replyEp = "{\"still_path\":null}";
  OK(art_fallback_url("https://episodes.metahub.space/tt0903747/1/2/w780.jpg", s, sizeof s) == 0, "still nulo");
  reply = "{\"movie_results\":[],\"tv_results\":[]}"; requests = 0;
  OK(art_fallback_url("https://episodes.metahub.space/tt0000001/1/1/w780.jpg", s, sizeof s) == 0, "serie desconhecida");
  OK(requests == 1, "no id, no episode request");
  OK(art_fallback_url("https://episodes.metahub.space/tt0903747/x/1/w780.jpg", s, sizeof s) == 0, "still mal formado");
  // The still stored the TMDB id (tmdbid/tt0903747) in the resolver's memory;
  // the tests below want the /find of a title never seen.
  art_source_cache_clear();
  // Explicit limit: real URLs are compacted in the arena; repeating the same
  // key updates the entry and does not consume space. After filling the table,
  // a new key is refused in an observable way.
  {
    int accepted = 0, refused = 0, i;
    char url[96], imdb[24];
    for (i = 0; i < 4096; i++) {
      snprintf(url, sizeof url, "https://capacity/%04d.jpg", i);
      snprintf(imdb, sizeof imdb, "tt%07d", i);
      if (art_fallback_register(url, imdb, 1)) accepted++; else refused++;
    }
    for (i = 0; i < 32; i++) {
      snprintf(url, sizeof url, "https://capacity-extra/%04d.jpg", i);
      if (!art_fallback_register(url, "tt9999999", 1)) refused++;
    }
    OK(accepted > 4000, "registry bounded aceita milhares de entradas");
    OK(refused > 0, "registry cheia recusa nova entrada");
    OK(art_fallback_register("https://capacity/0000.jpg", "tt0000000", 0) == 1,
       "re-registering after a full table still updates an existing key");
  }
  // VIRTUAL SOURCE URL ("Background do hero" setting): the TMDB or Trakt
  // background of a title that only brought Cinemeta's.
  reply = "{\"movie_results\":[{\"id\":278,\"backdrop_path\":\"/fundo.jpg\"}],\"tv_results\":[]}";
  OK(art_source_resolve("https://image.tmdb.org/t/p/w1280/x.jpg", s, sizeof s) == 0, "real url isn't virtual");
  OK(art_source_resolve("https://nuvio.invalid/arte/tmdb/w1280/tt0111161", s, sizeof s) == 1 &&
     !strcmp(s, "https://image.tmdb.org/t/p/w1280/fundo.jpg"), "virtual TMDB -> backdrop w1280");
  OK(strstr(lastUrl, "/3/find/tt0111161?api_key=CHAVE&external_source=imdb_id") != NULL, "virtual TMDB pede o /find");
  OK(art_source_resolve("https://nuvio.invalid/arte/tmdb/original/tt0111161", s, sizeof s) == 1 &&
     !strcmp(s, "https://image.tmdb.org/t/p/original/fundo.jpg"), "virtual TMDB original fora do Tizen");
  reply = "{\"movie_results\":[],\"tv_results\":[{\"id\":1396,\"backdrop_path\":\"/serie.jpg\"}]}";
  OK(art_source_resolve("https://nuvio.invalid/arte/tmdb/w1280/tt0903747", s, sizeof s) == 1 &&
     !strcmp(s, "https://image.tmdb.org/t/p/w1280/serie.jpg"), "virtual TMDB de serie");
  reply = "{\"movie_results\":[],\"tv_results\":[]}";
  OK(art_source_resolve("https://nuvio.invalid/arte/tmdb/w1280/tt9999999", s, sizeof s) == -1, "unknown virtual TMDB fails");
  OK(art_source_resolve("https://nuvio.invalid/arte/tmdb/w9999/tt0111161", s, sizeof s) == -1, "size outside the ladder");
  OK(art_source_resolve("https://nuvio.invalid/arte/tmdb/w1280/12345", s, sizeof s) == -1, "virtual without tt");
  // Format MEASURED with curl on 22/09 (/search/imdb/tt0111161?extended=full,images).
  replyTrakt = "[{\"type\":\"movie\",\"movie\":{\"ids\":{\"imdb\":\"tt0111161\"},"
    "\"images\":{\"logo\":[\"media.trakt.tv/images/movies/000/000/234/logos/medium/l.png.webp\"],"
    "\"fanart\":[\"media.trakt.tv/images/movies/000/000/234/fanarts/medium/d0.jpg.webp\"],"
    "\"poster\":[]}}}]";
  OK(art_source_resolve("https://nuvio.invalid/arte/trakt/medium/tt0111161", s, sizeof s) == 1 &&
     !strcmp(s, "https://media.trakt.tv/images/movies/000/000/234/fanarts/medium/d0.jpg.webp"), "virtual Trakt -> fanart");
  OK(strstr(lastUrlTrakt, "api.trakt.tv/search/imdb/tt0111161?") != NULL &&
     strstr(lastUrlTrakt, "images") != NULL, "virtual Trakt requests the search by id with images");
  OK(art_source_resolve("https://nuvio.invalid/arte/trakt/full/tt0111161", s, sizeof s) == 1 &&
     !strcmp(s, "https://media.trakt.tv/images/movies/000/000/234/fanarts/full/d0.jpg.webp"), "virtual Trakt full");
  replyTrakt = "[{\"type\":\"movie\",\"movie\":{\"images\":{\"fanart\":[]}}}]";
  OK(art_source_resolve("https://nuvio.invalid/arte/trakt/medium/tt1", s, sizeof s) == -1, "empty fanart fails");
  hasKeyTrakt = 0; replyTrakt = NULL;
  art_source_cache_clear();
  OK(art_source_resolve("https://nuvio.invalid/arte/trakt/medium/tt0111161", s, sizeof s) == -1, "no Trakt key fails");
  key2 = "";
  OK(art_source_resolve("https://nuvio.invalid/arte/tmdb/w1280/tt0111161", s, sizeof s) == -1, "no TMDB key fails");
  // RESOLVER MEMORY (resolve_ms of 408-640 ms on the C9): the second
  // question about the same title and source does not go to the network — not even at another size.
  art_source_cache_clear();
  art_source_cache_clock(clockFake);
  nowFake = 1000;
  key2 = "CHAVE"; hasKeyTrakt = 1;
  reply = "{\"movie_results\":[{\"id\":278,\"backdrop_path\":\"/fundo.jpg\"}],\"tv_results\":[]}";
  requests = 0;
  OK(art_source_resolve("https://nuvio.invalid/arte/tmdb/w1280/tt0111161", s, sizeof s) == 1 && requests == 1, "memoria: primeira vai a rede");
  reply = NULL;   // network "dropped": only the memory can answer
  OK(art_source_resolve("https://nuvio.invalid/arte/tmdb/w1280/tt0111161", s, sizeof s) == 1 &&
     !strcmp(s, "https://image.tmdb.org/t/p/w1280/fundo.jpg") && requests == 1, "memory: repeat without network");
  OK(art_source_resolve("https://nuvio.invalid/arte/tmdb/original/tt0111161", s, sizeof s) == 1 &&
     !strcmp(s, "https://image.tmdb.org/t/p/original/fundo.jpg") && requests == 1, "memoria: outro tamanho, mesma consulta");
  replyTrakt = "[{\"movie\":{\"images\":{\"fanart\":[\"media.trakt.tv/f/medium/a.jpg.webp\"]}}}]";
  requestsTrakt = 0;
  OK(art_source_resolve("https://nuvio.invalid/arte/trakt/medium/tt0111161", s, sizeof s) == 1 && requestsTrakt == 1, "memory: source is part of the key");
  replyTrakt = NULL;
  OK(art_source_resolve("https://nuvio.invalid/arte/trakt/full/tt0111161", s, sizeof s) == 1 &&
     !strcmp(s, "https://media.trakt.tv/f/full/a.jpg.webp") && requestsTrakt == 1, "memory: Trakt full comes from the stored medium");
  // Negative: the API answered with no background -> valid for 5 min, then asks again.
  reply = "{\"movie_results\":[],\"tv_results\":[]}";
  requests = 0;
  OK(art_source_resolve("https://nuvio.invalid/arte/tmdb/w1280/tt7777777", s, sizeof s) == -1 && requests == 1, "negativa: primeira pergunta");
  nowFake += 4 * 60 * 1000;
  OK(art_source_resolve("https://nuvio.invalid/arte/tmdb/w1280/tt7777777", s, sizeof s) == -1 && requests == 1, "negative: in force, no request");
  nowFake += 2 * 60 * 1000;
  reply = "{\"movie_results\":[{\"backdrop_path\":\"/novo.jpg\"}],\"tv_results\":[]}";
  OK(art_source_resolve("https://nuvio.invalid/arte/tmdb/w1280/tt7777777", s, sizeof s) == 1 &&
     !strcmp(s, "https://image.tmdb.org/t/p/w1280/novo.jpg") && requests == 2, "negativa: vencida pergunta de novo");
  // A network failure and a missing key do NOT become a negative.
  reply = NULL; requests = 0;
  OK(art_source_resolve("https://nuvio.invalid/arte/tmdb/w1280/tt6666666", s, sizeof s) == -1 && requests == 1, "rede falhou");
  reply = "{\"movie_results\":[{\"backdrop_path\":\"/volta.jpg\"}],\"tv_results\":[]}";
  OK(art_source_resolve("https://nuvio.invalid/arte/tmdb/w1280/tt6666666", s, sizeof s) == 1 && requests == 2, "network failure isn't stored");
  key2 = ""; requests = 0;
  OK(art_source_resolve("https://nuvio.invalid/arte/tmdb/w1280/tt5555555", s, sizeof s) == -1 && requests == 0, "no key, no request");
  key2 = "CHAVE";
  OK(art_source_resolve("https://nuvio.invalid/arte/tmdb/w1280/tt5555555", s, sizeof s) == 1 && requests == 1, "no key isn't stored");
  // Limit: 512 cells, the least recently used goes out. tt0111161 is touched in the
  // middle and survives; tt6666666 (the oldest untouched) goes out.
  { int i;
    char url[96];
    for (i = 0; i < 700; i++) {
      snprintf(url, sizeof url, "https://nuvio.invalid/arte/tmdb/w1280/tt%07d", 1000000 + i);
      art_source_resolve(url, s, sizeof s);
      if (i % 50 == 0) art_source_resolve("https://nuvio.invalid/arte/tmdb/w1280/tt0111161", s, sizeof s);
    }
    reply = NULL; requests = 0;
    OK(art_source_resolve("https://nuvio.invalid/arte/tmdb/w1280/tt0111161", s, sizeof s) == 1 && requests == 0, "LRU guarda o usado");
    OK(art_source_resolve("https://nuvio.invalid/arte/tmdb/w1280/tt6666666", s, sizeof s) == -1 && requests == 1, "LRU tira o antigo");
    OK(art_source_resolve("https://nuvio.invalid/arte/tmdb/w1280/tt1000699", s, sizeof s) == 1 && requests == 1, "LRU guarda o recente");
  }
  // Several threads at once (tex_cache's two network ones): no race.
  { pthread_t f[4];
    int errors = 0, i;
    reply = "{\"movie_results\":[{\"backdrop_path\":\"/f.jpg\"}],\"tv_results\":[]}";
    art_source_cache_clear();
    for (i = 0; i < 4; i++) pthread_create(&f[i], NULL, resolveEmThread, &errors);
    for (i = 0; i < 4; i++) pthread_join(f[i], NULL);
    OK(errors == 0, "fios concorrentes resolvem certo");
  }
  // ---- 23/09: TMDB by id, the OTHER backdrop, Apple, fanart.tv and anime.
  art_source_cache_clear();
  key2 = "CHAVE";
  // With the TMDB id in the virtual: ONE request, no /find, and it fills default and
  // other at once (append_to_response=images).
  reply = "{\"backdrop_path\":\"/pad.jpg\",\"id\":278,\"images\":{\"backdrops\":["
             "{\"file_path\":\"/pad.jpg\",\"iso_639_1\":null,\"vote_average\":7}," 
             "{\"file_path\":\"/txt.jpg\",\"iso_639_1\":\"en\",\"vote_average\":9},"
             "{\"file_path\":\"/alt.jpg\",\"iso_639_1\":null,\"vote_average\":6}]}}";
  requests = 0;
  OK(art_source_resolve("https://nuvio.invalid/arte/tmdb/w1280/tt0111161/m278", s, sizeof s) == 1 &&
     !strcmp(s, "https://image.tmdb.org/t/p/w1280/pad.jpg") && requests == 1, "tmdb with id: one request");
  OK(strstr(lastUrl, "/3/movie/278?append_to_response=images&include_image_language=null,en&api_key=CHAVE") != NULL &&
     !strstr(lastUrl, "/find/"), "tmdb with id: /movie/{id}, no /find");
  reply = NULL;
  OK(art_source_resolve("https://nuvio.invalid/arte/tmdbalt/w780/tt0111161/m278", s, sizeof s) == 1 &&
     !strcmp(s, "https://image.tmdb.org/t/p/w780/alt.jpg") && requests == 1, "tmdb other: came in the same request, no text");
  OK(art_source_resolved("https://nuvio.invalid/arte/tmdbalt/w1280/tt0111161", s, sizeof s) == 1 &&
     !strcmp(s, "https://image.tmdb.org/t/p/w1280/alt.jpg"), "resolved: no network, from memory");
  OK(art_source_resolved("https://nuvio.invalid/arte/tmdb/w1280/tt0000042", s, sizeof s) == 0, "resolved: doesn't know = 0");
  // Series without id: /find (default + id), then /tv/{id}/images for the other.
  reply = "{\"movie_results\":[],\"tv_results\":[{\"id\":1396,\"backdrop_path\":\"/bb.jpg\"}],"
             "\"backdrops\":[{\"file_path\":\"/bb.jpg\"},{\"file_path\":\"/bb2.jpg\"}]}";
  requests = 0;
  OK(art_source_resolve("https://nuvio.invalid/arte/tmdbalt/w1280/tt0903747", s, sizeof s) == 1 &&
     !strcmp(s, "https://image.tmdb.org/t/p/w1280/bb2.jpg") && requests == 2, "tmdb other without id: /find + /images");
  OK(strstr(lastUrl, "/3/tv/1396/images?include_image_language=null,en&api_key=CHAVE") != NULL, "tmdb outro: /tv/{id}/images");
  reply = NULL;
  OK(art_source_resolve("https://nuvio.invalid/arte/tmdb/w1280/tt0903747", s, sizeof s) == 1 &&
     !strcmp(s, "https://image.tmdb.org/t/p/w1280/bb.jpg") && requests == 2, "o /find ja guardou o padrao");
  OK(art_source_resolve("https://nuvio.invalid/arte/tmdb/w500/tt0903747", s, sizeof s) == -1, "w500 isn't a backdrop size");
  // A title TMDB does not know: the other becomes a negative and does not repeat the /find.
  reply = "{\"movie_results\":[],\"tv_results\":[]}"; requests = 0;
  OK(art_source_resolve("https://nuvio.invalid/arte/tmdbalt/w1280/tt0000404", s, sizeof s) == -1 && requests == 1, "outro desconhecido: um /find");
  OK(art_source_resolve("https://nuvio.invalid/arte/tmdbalt/w1280/tt0000404", s, sizeof s) == -1 && requests == 1, "outro desconhecido: negativa guardada");
  // Apple: via main's registration (trailer_apple_art), with title and year.
  OK(art_source_resolve("https://nuvio.invalid/arte/apple/1920/tt15239678/m/2024/Dune%3A%20Part%20Two", s, sizeof s) == -1,
     "apple without record: doesn't exist");
  art_source_set_apple(appleDouble);
  OK(art_source_resolve("https://nuvio.invalid/arte/apple/1920/tt15239678/m/2024/Dune%3A%20Part%20Two", s, sizeof s) == 1 &&
     !strcmp(s, "https://is1-ssl.mzstatic.com/image/thumb/X/1920x1080.jpg"), "apple -> mzstatic 1920x1080");
  OK(!strcmp(appleTitle, "Dune: Part Two") && appleYear == 2024 && !appleSeries, "apple recebe titulo decodificado, ano e tipo");
  appleCalls = 0;
  OK(art_source_resolve("https://nuvio.invalid/arte/apple/1280/tt15239678/m/2024/Dune%3A%20Part%20Two", s, sizeof s) == 1 &&
     strstr(s, "/1280x720.jpg") && appleCalls == 0, "apple 1280 comes from memory");
  OK(art_source_resolve("https://nuvio.invalid/arte/apple/1920/tt1/m/0/X", s, sizeof s) == -1, "apple without year: malformed");
  // Old URLs of this source no longer make network requests.
  requests = 0;
  OK(art_source_resolve("https://nuvio.invalid/arte/fanart/full/tt0111161/m/278", s, sizeof s) == -1 && requests == 0,
     "legacy fanart rejected without network");
  // Anime: kitsu:N directly; tt via Kitsu's search, AniList if it does not match.
  reply = "{\"data\":{\"id\":\"7442\",\"attributes\":{\"subtype\":\"TV\",\"coverImage\":{\"large\":\"https://media.kitsu.app/anime/cover_images/7442/large.jpg\"}}}}";
  OK(art_source_resolve("https://nuvio.invalid/arte/anime/large/kitsu:7442/s/2013/Attack%20on%20Titan", s, sizeof s) == 1 &&
     strstr(s, "/7442/large.jpg") && strstr(lastUrl, "kitsu.io/api/edge/anime/7442?"), "anime kitsu:N");
  reply = "{\"data\":[]}";
  replyPost = "{\"data\":{\"Media\":{\"bannerImage\":\"https:\\/\\/s4.anilist.co\\/b.jpg\",\"startDate\":{\"year\":2013}}}}";
  OK(art_source_resolve("https://nuvio.invalid/arte/anime/large/tt2560140/s/2013/Attack%20on%20Titan", s, sizeof s) == 1 &&
     !strcmp(s, "https://s4.anilist.co/b.jpg") && strstr(lastBodyPost, "Attack on Titan"), "anime tt: Kitsu empty, AniList");
  OK(art_source_resolve("https://nuvio.invalid/arte/anime/large/mal:1/s/0/", s, sizeof s) == 1 &&
     strstr(lastBodyPost, "idMal:1"), "anime mal:N through AniList");
  OK(art_source_resolve("https://nuvio.invalid/arte/tmdb/w1280/kitsu:1", s, sizeof s) == -1, "kitsu: so vale no anime");
  replyPost = NULL;
  // MESMA IMAGEM: url real igual (virtual resolvida) ou mesmos bytes.
  art_bytes_register("https://images.metahub.space/background/medium/tt0111161/img", "ABCDEFGH", 8);
  art_bytes_register("https://catalogo/bg.jpg", "ABCDEFGH", 8);
  art_bytes_register("https://image.tmdb.org/t/p/w1280/alt.jpg", "OUTRA", 5);
  OK(art_same_image("https://catalogo/bg.jpg", "https://images.metahub.space/background/medium/tt0111161/img"),
     "mesma imagem: bytes iguais em urls diferentes");
  OK(!art_same_image("https://nuvio.invalid/arte/tmdbalt/w1280/tt0111161", "https://catalogo/bg.jpg"),
     "same image: virtual resolved with different bytes");
  OK(art_same_image("https://nuvio.invalid/arte/tmdbalt/w1280/tt0111161", "https://image.tmdb.org/t/p/w1280/alt.jpg"),
     "same image: virtual resolved to the same url");
  OK(!art_same_image("https://nao/sei.jpg", "https://catalogo/bg.jpg"), "same image: no signature = doesn't know");
  // ONE PIECE: Cinemeta's numbering is not TMDB's (see replyOP).
  {
    char *cine = readFile("tests/fixtures/onepiece/cinemeta_tt0388629.json");
    OK(cine != NULL, "fixture do Cinemeta");
    art_source_cache_clear();
    modeOP = 1;
    OK(art_fallback_episodes("tt0388629", cine) == 1179, "1179 episodios de temporada > 0 registrados");
    free(cine);
    // S2E3 do Cinemeta = absoluto 11 = TMDB S1E11 (mesma data, 2000-01-26).
    OK(art_fallback_url("https://episodes.metahub.space/tt0388629/2/3/w780.jpg", s, sizeof s) == 1 &&
       !strcmp(s, "https://image.tmdb.org/t/p/original/b08je5NHtJwFnU5zXAH242fEuPT.jpg"),
       "One Piece S2E3 -> TMDB episodio 11");
    // S22E1: absolute 1085 on Cinemeta, but the date (2023-12-03) is that of 1086.
    OK(art_fallback_url("https://episodes.metahub.space/tt0388629/22/1/w780.jpg", s, sizeof s) == 1 &&
       !strcmp(s, "https://image.tmdb.org/t/p/original/iZVtHVlZTwvler8zxIlBuhoPRWN.jpg"),
       "One Piece S22E1 -> 1086 by date, not 1085 by absolute");
    // S23E1: absolute 1155 = last of TMDB's season 22; the date
    // (2026-04-05) goes past its end and matches in 23 (episode 1156).
    OK(art_fallback_url("https://episodes.metahub.space/tt0388629/23/1/w780.jpg", s, sizeof s) == 1 &&
       !strcmp(s, "https://image.tmdb.org/t/p/original/39legAikT7IK7yCWHzYQWHdEFPo.jpg"),
       "One Piece S23E1 -> temporada vizinha do TMDB");
    // Scroll again: nothing goes back to the network.
    requestsOP = 0;
    OK(art_fallback_url("https://episodes.metahub.space/tt0388629/2/3/w780.jpg", s, sizeof s) == 1 &&
       strstr(s, "/b08je5NHtJwFnU5zXAH242fEuPT.jpg") && requestsOP == 0, "matched still stays in memory");
    // Another episode of the same TMDB season: only the /episode/ 404, the
    // season is already stored (no /find, no /tv, no /season again).
    requestsOP = 0; requestsSeasonOP = 0;
    OK(art_fallback_url("https://episodes.metahub.space/tt0388629/21/11/w780.jpg", s, sizeof s) == 1 &&
       !strcmp(s, "https://image.tmdb.org/t/p/original/zuwp8uIf5qZ5nXRAjGPBVDVWa9N.jpg"),
       "One Piece S21E11 -> 902 by date");
    OK(requestsOP == 1 && requestsSeasonOP == 0, "temporada do TMDB guardada: um pedido so");
    // A series with no registered episodes and without the number on TMDB: 0, and the second
    // time asks for nothing (before: /find + 404 on every pass of the backoff).
    requestsOP = 0;
    OK(art_fallback_url("https://episodes.metahub.space/tt9999998/3/1/w780.jpg", s, sizeof s) == 0, "no record and 404: no still");
    OK(requestsOP == 2, "find + episode");
    requestsOP = 0;
    OK(art_fallback_url("https://episodes.metahub.space/tt9999998/3/1/w780.jpg", s, sizeof s) == 0 && requestsOP == 0,
       "stored 404: scrolling doesn't repeat the request");
    // Network down on /episode/: nothing is stored, the next pass asks.
    netFellSt = 1; requestsOP = 0;
    OK(art_fallback_url("https://episodes.metahub.space/tt9999998/3/2/w780.jpg", s, sizeof s) == 0, "network down: no still");
    netFellSt = 0;
    OK(art_fallback_url("https://episodes.metahub.space/tt9999998/3/2/w780.jpg", s, sizeof s) == 0 && requestsOP == 1,
       "network down doesn't become negative");
    modeOP = 0;
    art_source_cache_clear();
  }
  art_source_cache_clock(NULL);
  printf("%s\n", failures ? "art_fallback: FAILED" : "artereserva: ok");
  return failures ? 1 : 0;
}
